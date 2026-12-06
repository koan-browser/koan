# The new base replaces develop's old build; develop's later old-build work is dropped

> Date: 2026-12-06 · Status: decided · Decided by: owner

- **Merge:** develop was merged into `rethink/v1` with rethink's tree winning everywhere (`git merge -s ours`), so
  [#741](https://github.com/koan-browser/koan/pull/741) lands the new base on develop as-is.
- **Dropped, kept in history only:** the 31 old-build commits on develop after the split, including real profiles
  behind `kKoanRealProfiles` (#769 to #809), the agent tab-switch crash fix (#800), nightly signing keys (#768, #771),
  the 0.0.5-alpha.1 bump (#773) and the Pages deploy change (#815). Nothing was ported.
- **Why:** the old build is being remade, not continued; porting old-build code contradicts "nothing is ported by
  default" ([roadmap](../product/roadmap.md)). Profiles, nightly signing and the version get rethought on the new
  base when they come up; the old commits are the reference.
