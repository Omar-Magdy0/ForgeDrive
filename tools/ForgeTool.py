"""Desktop build entry point."""

from project import Project

project = Project("ForgeTool", "ForgeTool", "fdtool", asan_option="FD_TOOL_ASAN")

if __name__ == "__main__":
  raise SystemExit(project.main())
