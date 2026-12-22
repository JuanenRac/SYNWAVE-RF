# Changelog

All notable changes to this project are documented here.

## [Unreleased]

### Added

- Host model of the level and gain along an RF chain (`include/synwave/level_chain.hpp`): nominal level, worst-case window and statistical spread at every stage, saturation, overdrive flags and an output-window check. The chain is read from a key=value text (`tests/chain_model.cfg`) and malformed text is refused; the numbers are placeholders for the model, not design values. Test with hand-worked values.

### Changed

- README (eight languages) and architecture page regenerated from the shared sources.
- The name and e-mail of the author are now in the file headers and in an author section of the README in the eight languages.
- README (eight languages): SYNWAVE-UPDATER added to the related repositories.
- The workflows use the newer pinned versions of the actions they call.

## [0.0.1]

- Repository skeleton: Transmit permission rule where an unknown input counts as no; tests.
