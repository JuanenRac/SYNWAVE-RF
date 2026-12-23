# SYNWAVE-RF architecture

RF control: profiles, permission to transmit, calibration data and telemetry.

Arming is separate from applying a configuration, and software never overrides the hardware interlock. Amplifier design belongs to SYNWAVE-PA.

Flow: Operator (arm request) -> SYNWAVE-RF (permission rules) -> SYNWAVE-CONTROL (hardware interlock).

## Today

The permission rule in C++: transmit is allowed only when armed and every input is known and good. Unknown counts as no. Also a host model of the level and gain along an RF chain, with worst-case windows. With tests. The permission also requires the external reference when the profile needs it, a "local only" lock refuses remote orders, and an order to transmit counts only when it is given anew.

![Architecture](../images/architecture.svg)
