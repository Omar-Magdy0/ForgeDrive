drvCfg = {
  "Gpio": {"instances": [
    {"name": "Rise", "mode": "IN", "trigger": "rising"},
    {"name": "Fall", "mode": "IN", "initial": True, "trigger": "falling"},
    {"name": "Both", "mode": "IN", "trigger": "both"},
    {"name": "Plain", "mode": "IN", "initial": True},
    {"name": "Enable", "mode": "OUT_PP", "initial": True},
    {"name": "Drain", "mode": "OUT_OD"},
  ]},
}
