#pragma once
#include "FdrpcSession.h"
#include "ForgeTool.h"
class FdrpcTool {
  ForgeTool&                fg;
  FdrpcSession&             session;
  FdrpcSession::CallHandle& callHdl;
  FdrpcRegistry::Handle     displayed;
  bool rmw = false;
  bool readPending = false;
  char                      search[128]{};
  size_t                    selectedService_ = 0;
  int                       selectedMethod_  = 0;
public:
  using Method  = FdrpcSession::Method;
  using Message = FdrpcSession::Message;
  using Field   = FdrpcSession::Field;
  FdrpcTool(ForgeTool& app, FdrpcSession& rpc) : fg(app), session(rpc), callHdl(rpc.callHdl) {}
  static auto   GetRpcId(const Method* method) { return FdrpcSession::GetRpcId(method); }
  static auto   FindRpcMethods(auto&& services, std::string_view name, bool exact) { return FdrpcSession::FindRpcMethods(services, name, exact); }
  auto          Search(std::string_view name, bool exact = false) const { return session.Search(name, exact); }
  bool          Busy() const { return session.Busy(); }
  void          Prepare(const Method* method, const std::string& args) { session.Prepare(method, args); }
  auto          OperationId() const { return session.OperationId(); }
  const Method* Selected() const;
  void          Select(const Method* method);
  const Method* MethodSelection();
  static bool   DrawOneofInput(Message* msg, const Field* field);
  static void   DrawFieldInputRepeated(Message* msg, const Field* field);
  static void   DrawFieldInput(Message* msg, const Field* field);
  static void   DrawMessageInput(Message* msg, const std::string& name = "", const Message* identity = nullptr);
  static void   DrawMessageOutput(Message* msg, const std::string& name = "");
  void          DrawError(ImVec2 dim);
  bool          RenderRpcEx(ImVec2 dim);
  bool          RenderRpcRet(ImVec2 dim);
};
