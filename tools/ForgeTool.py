"""Desktop build entry point."""

from Project import Project

project = Project("ForgeTool", "ForgeTool", "fdtool", asanOption="FD_TOOL_ASAN")

if __name__ == "__main__":
  raise SystemExit(project.Main())
