def procedures(device, transport):
  for number in (2, 3):
    instance = {"name": "Pulse", "tim": number, "irq": {"tim": 2}}
    yield f"timer{number}", f"TIM-{number}", {"drv": {"simulated_delay": True}, "timer": {"instances": [instance]}}
