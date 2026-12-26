# SYNWAVE-RF architecture

RF control: profiles, permission to transmit, calibration data and telemetry.

Arming is separate from applying a configuration, and software never overrides the hardware interlock. Amplifier design belongs to SYNWAVE-PA.

Flow: Operator (arm request) -> SYNWAVE-RF (permission rules) -> SYNWAVE-CONTROL (hardware interlock).

## Today

The permission rule in C++: transmit is allowed only when armed and every input is known and good. Unknown counts as no. Also a host model of the level and gain along an RF chain, with worst-case windows. With tests. The permission also requires the external reference when the profile needs it, a "local only" lock refuses remote orders, and an order to transmit counts only when it is given anew.

Also a DAB modulator in software, `synwave-dabmod`: from ETI(NI) to a file of I/Q samples in transmission modes I to IV, with a FIR low-pass. It only writes files; no radio is opened. See [docs/DAB_MODULATOR.md](DAB_MODULATOR.md). With `--sfn` the modulator places each frame by the time stamp of ETI (single frequency networks), and it can add transmitter identification (TII), crest factor reduction and predistortion against a SIMULATED amplifier; all off by default.

That modulator is the reference one of SYNWAVE, compared sample by sample with those of SYNWAVE-MUX and SYNWAVE-RF-ANALYZER, and can put several transmitters in the TII, smooth the symbol edges and loop a recording.

![Architecture](../images/architecture.svg)
