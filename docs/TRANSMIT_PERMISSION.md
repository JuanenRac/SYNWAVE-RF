# Transmit permission

The software side of the permission (`include/synwave/tx_permission.hpp`). The hardware interlock stays the last authority, and nothing here drives any hardware.

Every condition is unknown until heard from, and unknown counts as no.

| Condition | Field |
|---|---|
| Armed | `armed` |
| Interlock closed and independent permission | `interlock` |
| Clock valid | `clock` |
| Amplifier ready | `amplifier` |
| Power ready | `power` |
| Mute feedback valid | `mute_feedback` |
| Supervisor heartbeat | `heartbeat` |
| FPGA, converter and link ready | `converter` |
| Approved configuration active | `configuration` |
| No latched fault | `no_latched_fault` |
| External reference, unless the profile can run without it | `external_reference`, `reference_required` |
| Order to transmit, separate from arming | `on_air_ordered` |
| For a remote order, the "local only" lock read and not set | `remote_allowed`, `order_is_local` |

`transmit_permitted()` answers for one instant. `TransmitGate` adds memory: the order has to be seen withdrawn with everything else good and then given; after any loss a new order is needed.
