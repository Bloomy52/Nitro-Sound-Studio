# Optional local fixtures

CTest uses only synthetic archives built in `tests/*.py`. No game audio is committed.

To also check a real archive, set `DS_STUDIO_TEST_SDAT` to the absolute path of a lawfully obtained `.sdat` before running CTest. Optionally set `DS_STUDIO_COMPARE_NDSPY=1` and point `PYTHONPATH` at a pinned ndspy checkout for independent catalog comparison. Keep real files outside the repository (`test_sdats/` is git-ignored) and record only their SHA-256 and test results.
