#include "FdrpcTool.h"
#include "Abf.h"
#include <algorithm>
#include <format>
#include <google/protobuf/util/json_util.h>
const FdrpcTool::Method* FdrpcTool::Selected() const {
  if (!session.Schema() || selectedService_ >= session.Schema()->Services().size()) return nullptr;
  if (selectedMethod_ < 0 || selectedMethod_ >= session.Schema()->Services()[selectedService_]->method_count()) return nullptr;
  return session.Schema()->Services()[selectedService_]->method(selectedMethod_);
}
void FdrpcTool::Select(const Method* method) {
  if (!session.Schema()) throw std::invalid_argument("No schema");
  auto it = std::ranges::find(session.Schema()->Services(), method->service());
  if (it == session.Schema()->Services().end()) throw std::invalid_argument("Unknown service");
  session.DiscardRead();
  rmw = readPending = false;
  displayed        = session.Schema();
  selectedService_ = it - session.Schema()->Services().begin();
  selectedMethod_  = method->index();
}
const FdrpcTool::Method* FdrpcTool::MethodSelection() {
  if (!session.Schema() || session.Schema()->Services().empty()) return nullptr;
  ImGui::InputTextWithHint("##search", "Search RPC", search, sizeof(search));
  if (*search) {
    auto matches = Search(search);
    if (rmw) std::erase_if(matches, [](auto* item) { return !FdrpcSession::Getter(item); });
    if (matches.empty()) ImGui::TextUnformatted("No matching RPC");
    else if (ImGui::BeginCombo("Matches", Selected() ? Selected()->full_name().c_str() : "Select")) {
      for (auto* match : matches)
        if (ImGui::Selectable(match->full_name().c_str(), match == Selected())) {
          selectedService_ = std::ranges::find(session.Schema()->Services(), match->service()) - session.Schema()->Services().begin();
          selectedMethod_ = match->index();
        }
      ImGui::EndCombo();
    }
  }
  if (selectedService_ >= session.Schema()->Services().size()) selectedService_ = 0;
  const auto* service = session.Schema()->Services()[selectedService_];
  if (ImGui::BeginCombo("SERVICE", service->name().c_str())) {
    for (size_t i = 0; i < session.Schema()->Services().size(); ++i) {
      const auto* item = session.Schema()->Services()[i];
      if (ImGui::Selectable(item->name().c_str(), selectedService_ == i)) {
        selectedService_ = i;
        selectedMethod_  = rmw ? -1 : 0;
      }
      if (selectedService_ == i) ImGui::SetItemDefaultFocus();
    }
    ImGui::EndCombo();
  }
  service = session.Schema()->Services()[selectedService_];
  if (service->method_count() == 0) return nullptr;
  if (selectedMethod_ >= service->method_count()) selectedMethod_ = rmw ? -1 : 0;
  const auto* method = Selected();
  auto        methodLabel = [&](const auto* method) { if (rmw) return method->name().substr(3); return method->name() + " (ID: " + std::to_string(GetRpcId(method)) + ")"; };
  // RPC selection
  if (ImGui::BeginCombo("RPC", method ? methodLabel(method).c_str() : "Select")) {
    for (int i = 0; i < service->method_count(); ++i) {
      const auto* item = service->method(i);
      if (rmw && !FdrpcSession::Getter(item)) continue;
      if (ImGui::Selectable(methodLabel(item).c_str(), selectedMethod_ == i)) selectedMethod_ = i;
      if (selectedMethod_ == i) ImGui::SetItemDefaultFocus();
    }
    ImGui::EndCombo();
  }
  return Selected();
}
void FdrpcTool::DrawFieldInputRepeated(Message* msg, const Field* field) {
  const auto* refl  = msg->GetReflection();
  const int   count = refl->FieldSize(*msg, field);
  ImGui::PushID(field->name().c_str());
  const std::string indexedName = field->name() + " [";
  for (int i = 0; i < count; ++i) {
    ImGui::PushID(i);
    const std::string name   = indexedName + std::to_string(i) + "]";
    bool              remove = ImGui::SmallButton("-");
    ImGui::SameLine();
    switch (field->cpp_type()) {
    case Field::CPPTYPE_INT32: {
      auto v = refl->GetRepeatedInt32(*msg, field, i);
      if (ImGui::InputInt(name.c_str(), &v)) refl->SetRepeatedInt32(msg, field, i, v);
      break;
    }
    case Field::CPPTYPE_INT64: {
      auto v = refl->GetRepeatedInt64(*msg, field, i);
      if (ImGui::InputScalar(name.c_str(), ImGuiDataType_S64, &v)) refl->SetRepeatedInt64(msg, field, i, v);
      break;
    }
    case Field::CPPTYPE_UINT32: {
      auto v = refl->GetRepeatedUInt32(*msg, field, i);
      if (ImGui::InputScalar(name.c_str(), ImGuiDataType_U32, &v)) refl->SetRepeatedUInt32(msg, field, i, v);
      break;
    }
    case Field::CPPTYPE_UINT64: {
      auto v = refl->GetRepeatedUInt64(*msg, field, i);
      if (ImGui::InputScalar(name.c_str(), ImGuiDataType_U64, &v)) refl->SetRepeatedUInt64(msg, field, i, v);
      break;
    }
    case Field::CPPTYPE_DOUBLE: {
      auto v = refl->GetRepeatedDouble(*msg, field, i);
      if (ImGui::InputDouble(name.c_str(), &v, 0, 0, "%.17g")) refl->SetRepeatedDouble(msg, field, i, v);
      break;
    }
    case Field::CPPTYPE_FLOAT: {
      auto v = refl->GetRepeatedFloat(*msg, field, i);
      if (ImGui::InputFloat(name.c_str(), &v, 0, 0, "%.9g")) refl->SetRepeatedFloat(msg, field, i, v);
      break;
    }
    case Field::CPPTYPE_BOOL: {
      auto v = refl->GetRepeatedBool(*msg, field, i);
      if (ImGui::Checkbox(name.c_str(), &v)) refl->SetRepeatedBool(msg, field, i, v);
      break;
    }
    case Field::CPPTYPE_ENUM: {
      const auto* enum_desc = field->enum_type();
      int         value     = refl->GetRepeatedEnumValue(*msg, field, i);
      const auto* current   = enum_desc->FindValueByNumber(value);
      if (ImGui::BeginCombo(name.c_str(), current ? current->name().c_str() : "Unknown")) {
        for (int n = 0; n < enum_desc->value_count(); ++n) {
          const auto* item = enum_desc->value(n);
          if (ImGui::Selectable(item->name().c_str(), item->number() == value)) refl->SetRepeatedEnumValue(msg, field, i, item->number());
        }
        ImGui::EndCombo();
      }
      break;
    }
    case Field::CPPTYPE_STRING: {
      std::string value = refl->GetRepeatedString(*msg, field, i);
      char        buffer[1024]{};
      std::copy_n(value.data(), std::min(value.size(), sizeof(buffer) - 1), buffer);
      if (ImGui::InputText(name.c_str(), buffer, sizeof(buffer))) refl->SetRepeatedString(msg, field, i, buffer);
      break;
    }
    case Field::CPPTYPE_MESSAGE: DrawMessageInput(refl->MutableRepeatedMessage(msg, field, i), name); break;
    }
    ImGui::PopID();
    if (remove) {
      refl->SwapElements(msg, field, i, count - 1);
      refl->RemoveLast(msg, field);
      break;
    }
  }
  if (ImGui::SmallButton("+")) {
    switch (field->cpp_type()) {
    case Field::CPPTYPE_INT32: refl->AddInt32(msg, field, 0); break;
    case Field::CPPTYPE_INT64: refl->AddInt64(msg, field, 0); break;
    case Field::CPPTYPE_UINT32: refl->AddUInt32(msg, field, 0); break;
    case Field::CPPTYPE_UINT64: refl->AddUInt64(msg, field, 0); break;
    case Field::CPPTYPE_DOUBLE: refl->AddDouble(msg, field, 0); break;
    case Field::CPPTYPE_FLOAT: refl->AddFloat(msg, field, 0); break;
    case Field::CPPTYPE_BOOL: refl->AddBool(msg, field, false); break;
    case Field::CPPTYPE_ENUM: refl->AddEnum(msg, field, field->default_value_enum()); break;
    case Field::CPPTYPE_STRING: refl->AddString(msg, field, ""); break;
    case Field::CPPTYPE_MESSAGE: refl->AddMessage(msg, field); break;
    }
  }
  ImGui::PopID();
}
bool FdrpcTool::DrawOneofInput(Message* msg, const Field* field) {
  const auto* oneof = field->containing_oneof();
  if (!oneof) return true;
  const auto* refl   = msg->GetReflection();
  const auto* active = refl->GetOneofFieldDescriptor(*msg, oneof);
  if (field == oneof->field(0)) {
    const char* preview = active ? active->name().c_str() : "None";
    if (ImGui::BeginCombo(oneof->name().c_str(), preview)) {
      ImGui::PushID(oneof->name().c_str());
      for (int i = 0; i < oneof->field_count(); ++i) {
        const auto* item = oneof->field(i);
        if (ImGui::Selectable(item->name().c_str(), active == item)) {
          refl->ClearOneof(msg, oneof);
          switch (item->cpp_type()) {
          case Field::CPPTYPE_INT32: refl->SetInt32(msg, item, item->default_value_int32()); break;
          case Field::CPPTYPE_INT64: refl->SetInt64(msg, item, item->default_value_int64()); break;
          case Field::CPPTYPE_UINT32: refl->SetUInt32(msg, item, item->default_value_uint32()); break;
          case Field::CPPTYPE_UINT64: refl->SetUInt64(msg, item, item->default_value_uint64()); break;
          case Field::CPPTYPE_DOUBLE: refl->SetDouble(msg, item, item->default_value_double()); break;
          case Field::CPPTYPE_FLOAT: refl->SetFloat(msg, item, item->default_value_float()); break;
          case Field::CPPTYPE_BOOL: refl->SetBool(msg, item, item->default_value_bool()); break;
          case Field::CPPTYPE_ENUM: refl->SetEnum(msg, item, item->default_value_enum()); break;
          case Field::CPPTYPE_STRING: refl->SetString(msg, item, item->default_value_string()); break;
          case Field::CPPTYPE_MESSAGE: refl->MutableMessage(msg, item); break;
          }
          active = item;
        }
        if (active == item) ImGui::SetItemDefaultFocus();
      }
      ImGui::PopID();
      ImGui::EndCombo();
    }
  }
  return active == field;
}
void FdrpcTool::DrawFieldInput(Message* msg, const Field* field) {
  const char* name = field->name().c_str();
  const auto* refl = msg->GetReflection();
  if (field->is_map()) {
    // Protobuf maps are represented by repeated entry messages. Reuse the
    // repeated-field editor so each entry exposes editable key/value fields
    // and can be added or removed with the existing controls.
    DrawFieldInputRepeated(msg, field);
    return;
  }
  if (!DrawOneofInput(msg, field)) return;
  if (field->is_repeated()) {
    DrawFieldInputRepeated(msg, field);
    return;
  }
  switch (field->cpp_type()) {
  case Field::CPPTYPE_INT32: {
    auto v = refl->GetInt32(*msg, field);
    if (ImGui::InputInt(name, &v)) refl->SetInt32(msg, field, v);
    break;
  }
  case Field::CPPTYPE_INT64: {
    auto v = refl->GetInt64(*msg, field);
    if (ImGui::InputScalar(name, ImGuiDataType_S64, &v)) refl->SetInt64(msg, field, v);
    break;
  }
  case Field::CPPTYPE_UINT32: {
    auto v = refl->GetUInt32(*msg, field);
    if (ImGui::InputScalar(name, ImGuiDataType_U32, &v)) refl->SetUInt32(msg, field, v);
    break;
  }
  case Field::CPPTYPE_UINT64: {
    auto v = refl->GetUInt64(*msg, field);
    if (ImGui::InputScalar(name, ImGuiDataType_U64, &v)) refl->SetUInt64(msg, field, v);
    break;
  }
  case Field::CPPTYPE_DOUBLE: {
    auto v = refl->GetDouble(*msg, field);
    if (ImGui::InputDouble(name, &v, 0, 0, "%.17g")) refl->SetDouble(msg, field, v);
    break;
  }
  case Field::CPPTYPE_FLOAT: {
    auto v = refl->GetFloat(*msg, field);
    if (ImGui::InputFloat(name, &v, 0, 0, "%.9g")) refl->SetFloat(msg, field, v);
    break;
  }
  case Field::CPPTYPE_BOOL: {
    auto v = refl->GetBool(*msg, field);
    if (ImGui::Checkbox(name, &v)) refl->SetBool(msg, field, v);
    break;
  }
  case Field::CPPTYPE_ENUM: {
    const auto* enum_desc = field->enum_type();
    int         v         = refl->GetEnumValue(*msg, field);
    auto        prev      = enum_desc->FindValueByNumber(v) ? enum_desc->FindValueByNumber(v)->name().c_str() : "Unknown";
    if (ImGui::BeginCombo(name, prev)) {
      ImGui::PushID(name);
      for (int i = 0; i < enum_desc->value_count(); ++i) {
        const auto* item     = enum_desc->value(i);
        bool        selected = item->number() == v;
        if (ImGui::Selectable(item->name().c_str(), selected)) refl->SetEnumValue(msg, field, item->number());
        if (selected) ImGui::SetItemDefaultFocus();
      }
      ImGui::PopID();
      ImGui::EndCombo();
    }
    break;
  }
  case Field::CPPTYPE_STRING: {
    std::string value = refl->GetString(*msg, field);
    char        buffer[1024]{};
    std::copy_n(value.data(), std::min(value.size(), sizeof(buffer) - 1), buffer);
    if (ImGui::InputText(name, buffer, sizeof(buffer))) refl->SetString(msg, field, buffer);
    break;
  }
  case Field::CPPTYPE_MESSAGE: DrawMessageInput(refl->MutableMessage(msg, field), name); break;
  }
}
void FdrpcTool::DrawMessageInput(Message* msg, const std::string& name, const Message* identity) {
  const auto*       desc     = msg->GetDescriptor();
  const std::string nodeName = desc->name() + (name.empty() ? "" : " " + name);
  const std::string fullName = desc->full_name() + nodeName;
  if (!ImGui::TreeNodeEx(nodeName.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) return;
  ImGui::PushID(fullName.c_str());
  std::unique_ptr<Message> readOnly;
  for (int i = 0; i < desc->field_count(); ++i) {
    auto* field = desc->field(i);
    if (identity && identity->GetDescriptor()->FindFieldByName(field->name())) {
      // Nested editors can materialize absent messages even when disabled.
      if (!readOnly) {
        readOnly.reset(msg->New());
        readOnly->CopyFrom(*msg);
      }
      ImGui::BeginDisabled();
      DrawFieldInput(readOnly.get(), field);
      ImGui::EndDisabled();
    } else DrawFieldInput(msg, field);
  }
  ImGui::TreePop();
  ImGui::PopID();
}
void FdrpcTool::DrawMessageOutput(Message* msg, const std::string& name) {
  ImGui::BeginDisabled();
  DrawMessageInput(msg, name);
  ImGui::EndDisabled();
}
bool FdrpcTool::RenderRpcEx(ImVec2 dim) {
  if (!ImGui::BeginChild("RpcEx", dim)) {
    ImGui::EndChild();
    return false;
  }
  if (!session.Schema()) {
    std::string err = session.err.empty() ? "Loading schema" : session.err;
    ImGui::InputTextMultiline("##diagnostics", err.data(), err.size() + 1, ImVec2(-1, -1), ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_WordWrap);
    ImGui::EndChild();
    return false;
  }
  if (displayed != session.Schema()) {
    readPending = false;
    displayed        = session.Schema();
    selectedMethod_  = rmw ? -1 : 0;
    selectedService_ = 0;
  }
  bool send = false;
  auto* previous = Selected();
  ImGui::BeginDisabled(Busy() && !rmw);
  if (ImGui::Checkbox("RMW Mode", &rmw)) {
    session.DiscardRead();
    readPending = false;
    selectedMethod_ = rmw ? -1 : 0;
    previous = nullptr;
  }
  auto* desc = MethodSelection();
  ImGui::EndDisabled();
  if (rmw && (desc != previous || (desc && !session.GetterArgs()))) {
    session.SelectRead(desc);
    readPending = desc && !session.GetterArgs()->GetDescriptor()->field_count();
  }
  bool ready = !Busy();
  if (rmw && desc) {
    auto* args = session.GetterArgs();
    const bool parameterized = args->GetDescriptor()->field_count() != 0;
    if (parameterized) DrawMessageInput(args, "Getter");
    const bool loaded = session.ReadReady(desc);
    ImGui::BeginDisabled(Busy());
    if (ImGui::SmallButton(parameterized && !loaded ? "Read" : "Refresh")) {
      if (loaded) ImGui::OpenPopup("Refresh configuration?");
      else readPending = true;
    }
    if (ImGui::BeginPopupModal("Refresh configuration?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
      ImGui::TextUnformatted("Discard edits and read current values?");
      if (ImGui::Button("Refresh")) {
        readPending = true;
        ImGui::CloseCurrentPopup();
      }
      ImGui::SameLine();
      if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
      ImGui::EndPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (readPending && !Busy()) {
      session.PrepareRead(desc);
      readPending = false;
      ImGui::EndChild();
      return true;
    }
    ready = ready && loaded;
  }
  ImGui::BeginDisabled(!ready);
  if (desc) {
    send = ImGui::Button("Send");
    ImGui::SameLine();
    ImGui::Text("REQ:%u", callHdl.rid);
    ImGui::Separator();
    if (!rmw && desc != callHdl.desc) {
      const bool chain = callHdl.desc && callHdl.ret && (callHdl.desc->output_type() == desc->input_type());
      callHdl.desc     = desc;
      if (chain) callHdl.arg.reset(callHdl.ret.release());
      else callHdl.arg = session.Schema()->New(desc->input_type());
      callHdl.ret  = session.Schema()->New(desc->output_type());
      callHdl.desc = desc;
    }
    if (!rmw || ready)
      DrawMessageInput(callHdl.arg.get(), "", rmw ? session.GetterArgs() : nullptr);
    if (ready && ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) {
      send |= ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
    }
  }
  ImGui::EndDisabled();
  ImGui::EndChild();
  return send;
}
bool FdrpcTool::RenderRpcRet(ImVec2) {
  ImGui::BeginGroup();
  const float errorHeight  = 80.0f;
  const float outputHeight = ImGui::GetContentRegionAvail().y - errorHeight - ImGui::GetStyle().ItemSpacing.y;
  ImGui::BeginChild("RpcRetOutput", ImVec2(0, outputHeight), ImGuiChildFlags_None);
  if (callHdl.ret) { DrawMessageOutput(callHdl.ret.get()); }
  ImGui::EndChild();
  ImGui::PushFont(fg.Style().fonts.S);
  if (ImGui::SmallButton("Clear")) session.dispatchErr.clear();
  DrawError(ImVec2(0, 0));
  ImGui::PopFont();
  ImGui::EndGroup();
  return false;
}
void FdrpcTool::DrawError(ImVec2 dim) {
  ImGui::BeginChild("DispatchErrors", dim, ImGuiChildFlags_Borders);
  ImGui::PushStyleColor(ImGuiCol_Text, fg.Style().colors.Error);
  for (const auto& err : session.dispatchErr) ImGui::TextWrapped("%s", err.c_str());
  ImGui::PopStyleColor();
  ImGui::EndChild();
}