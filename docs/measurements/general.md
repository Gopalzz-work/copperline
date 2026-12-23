# General rules

These rules measure one net or two objects. They have no fix, because no single edit is good for each kind of object. The rule for a check by a person never has a result.

| Rule | How it measures | Error | Incomplete |
|---|---|---|---|
| Trace length (`general.trace_length`) | The smallest and the largest routed length of the nets that are the subject. The length is the one of KiCad: see "The routed length" for nets with the same length. | Some nm for a simple net. See the limits of the routed length. | A net is not completely routed, or the setting for the height of the vias is not known and changes the value |
| Number of vias (`general.via_count`) | The smallest and the largest number of vias of these nets. A pin with a plated hole counts as a via if traces on two layers end in it. | 0 | A net is not completely routed |
| Distance (`general.distance`) | The smallest and the largest distance from copper to copper between the subject and each other object, in the plane of the board. | 2 nm, or 1 µm at a curve | An object has no copper, or a zone has no fill |

**Known limits**

- A part or a pin as the subject of the first two rules gives all its nets.
- Distance: each object that is not the subject counts, also a part with the role of a reference. A net with this role does not count, because it only says which net is the ground.
- Distance: between two nets, the fan-out of a part that both nets connect to does not count.
- Distance: for two very large nets the check needs some seconds, because it compares all their objects: 12.6 s for the ground net and the 3.3 V net of a board with 1,500 parts. All other checks need less than 1 ms there.
