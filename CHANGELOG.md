# Changelog

All notable changes to this project are documented here.

## [Unreleased]

### Added

- Host model of the level and gain along an RF chain (`include/synwave/level_chain.hpp`): nominal level, worst-case window and statistical spread at every stage, saturation, overdrive flags and an output-window check. The chain is read from a key=value text (`tests/chain_model.cfg`) and malformed text is refused; the numbers are placeholders for the model, not design values. Test with hand-worked values.

- Tests of the limits and failures of the level chain model (`tests/test_level_chain_limits.cpp`): the text of every refusal, values that are not finite numbers, keys and indexes that are not allowed, the largest chain the parser takes, overdrive and saturation exactly on their limits, a level already past saturation, and the edges of the output window.
- Test of every combination of the transmit conditions (`tests/test_tx_permission_table.cpp`): permission is given in exactly one of the 162.

### Changed

- README (eight languages) and architecture page regenerated from the shared sources.
- The name and e-mail of the author are now in the file headers and in an author section of the README in the eight languages.
- README (eight languages): SYNWAVE-UPDATER added to the related repositories.
- The workflows use the newer pinned versions of the actions they call.

## [0.0.1]

- Repository skeleton: Transmit permission rule where an unknown input counts as no; tests.
