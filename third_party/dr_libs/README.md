# dr_libs: dr_mp3 and dr_flac (vendored)

- Upstream: https://github.com/mackron/dr_libs (David Reid)
- `dr_mp3.h` v0.7.4: tag `mp3-0.7.4`, commit `aec2dd20667f54acfdb66031217df6d240f56c52`; unmodified.
  sha256 `f5c8020eeebb79877184432efdd2651f24869f5bb8f379d45450fd0aed1ee915`
- `dr_flac.h` v0.13.4: tag `flac-0.13.4`, commit `806ee9ada8ca9827b22f76827f739c290f37ba48`.
  - Upstream sha256 `b8078eeb5d523502eb7964508cd7ec8450bc79d383bec90aa17fd9e2fefd9c24`.
  - **FM change:** `fm-pr360-prediction-overflow.diff` applied; patched sha256
    `13182f216b2c0ccdf2f56dac694daf8776135651a1eda85486c86d6f1509713f`. See below.
- `LICENSE`: the upstream file, unmodified (from tag `mp3-0.7.4`). It offers a choice of Public
  Domain (Unlicense) OR MIT No Attribution (MIT-0), Copyright 2020 David Reid.

Used only by `engine/audio/AudioCodecs.cpp`, the single translation unit that compiles them
(`DR_MP3_NO_STDIO`, `DR_FLAC_NO_STDIO`, `DR_FLAC_NO_OGG`), for `fm::AudioDecoder` (MP3 and FLAC).
Do not compile their implementations in a second TU, because the symbols have external linkage.

## FM change to dr_flac.h (PR mackron/dr_libs#360)

Damaged FLAC streams can make the 32-bit LPC prediction overflow a signed `int`. That is undefined
behaviour: UBSan reported it 238 times in 40,000 mutated fixtures, and ASan reported no memory
errors. v0.13.4 only hides this from clang's sanitizer (`no_sanitize("signed-integer-overflow")`).

The fix is in PR #360 by Johan Sjöblom, which upstream closed unmerged on 2026-11-17. It computes
the prediction in unsigned arithmetic, so damaged input wraps in a well-defined way. The diff is
kept here verbatim (`fm-pr360-prediction-overflow.diff`, fetched from the PR; sha256
`7861c223560e70a34cc33479dd8174a26ce8ae3112c73ec722ca1a6a52ce97a4`).

Verification (FM harness):
- The decoded PCM of all 6 genuine fixtures is bit-identical before and after the patch.
- The output of the 40,000 mutated inputs is also identical: digest `8a50254314082030` both times,
  with 11,464 accepted and 28,536 rejected.
- UBSan reports went from 238 to 0.

To update:
1. Replace the headers with a newer upstream release.
2. Re-apply the diff, or drop it if upstream fixed the overflow.
3. Update the commits and sha256 values above.
4. Run `audio_gltf_port_test` with sanitizers, raising the fuzz budget with
   `FM_FUZZ_ITERS=40000 FM_FUZZ_SEED=<n>`.
