# SYNWAVE-RF architecture

RF control: profiles, permission to transmit, calibration data and telemetry.

Arming is separate from applying a configuration, and software never overrides the hardware interlock. Amplifier design belongs to SYNWAVE-PA.

Flow: Operator (arm request) -> SYNWAVE-RF (permission rules) -> SYNWAVE-CONTROL (hardware interlock).

## Today

The permission rule in C++: transmit is allowed only when armed and every input is known and good. Unknown counts as no. With tests.

![Architecture](../images/architecture.svg)
