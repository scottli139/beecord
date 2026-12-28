<!-- Thanks for the PR! Please fill this out — it makes review much faster. -->

## Summary

<!-- What does this PR change and why? If it fixes an issue, use "Fixes #123". -->

## Test evidence

<!-- Paste output tails for the gates required for your change scope (TESTING.md §2:
https://github.com/scottli139/beecord/blob/main/docs/TESTING.md).
For documentation/image-only changes, note the link checks and `git diff --check` instead of running product suites — never claim tests passed if they were not run. -->

```text
Commands run and result tail (or N/A with reason):
```

## Checklist

- [ ] Applicable test gates pass (evidence above, or N/A reason given)
- [ ] Protocol/design docs updated if behavior changed (`docs/BUZZLINK.md`, design docs)
- [ ] Every non-merge commit has a matching `Signed-off-by` trailer (`git commit -s` — DCO; fix existing commits with `git rebase --signoff upstream/main` then `git push --force-with-lease`; see [CONTRIBUTING.md](https://github.com/scottli139/beecord/blob/main/CONTRIBUTING.md))
- [ ] No secrets, API keys, personal data, or real recordings included (synthetic samples only)
- [ ] No third-party trademarks, proprietary protocol constants, or binary material without rights
- [ ] New/changed logic has tests; protocol-layer changes include test vectors (TESTING.md §3/§6)
