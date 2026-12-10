# Agent instructions

Read `docs/ENGINEERING_JOURNAL.md` before editing. Update that journal before ending a session.

Follow `docs/CODING_STANDARD.md`. Build, test, and package through `./tools/build.sh` and `./tools/release.sh`. Do not bypass a missing command; extend the script.

Do not push, tag, or publish. Do not rewrite published history. Do not modify other ecosystem repositories. Preserve the legacy `inc/` layout and camelCase methods. New API stays in `include/ouroboros/`.

Do not claim lock-free progress, physical DMA qualification, or on-target timing without a measurement recorded in the journal. A short soak is not eight-hour endurance.
