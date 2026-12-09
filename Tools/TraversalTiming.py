def playback_rate(keys, t):
    if not keys:
        return 1
    if t <= keys[0]["Time"]:
        return keys[0]["Value"]
    for a, b in zip(keys, keys[1:]):
        if t > b["Time"]:
            continue
        delta = b["Time"] - a["Time"]
        x = (t - a["Time"]) / delta
        if a["InterpMode"] == "RCIM_Linear":
            return a["Value"] + (b["Value"] - a["Value"]) * x
        if a["InterpMode"] == "RCIM_Constant":
            return a["Value"]
        return (
            (1 + 2 * x) * (1 - x) ** 2 * a["Value"]
            + x * (1 - x) ** 2 * delta * a["LeaveTangent"]
            + x * x * (3 - 2 * x) * b["Value"]
            + x * x * (x - 1) * delta * b["ArriveTangent"]
        )
    return keys[-1]["Value"]
