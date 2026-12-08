# How we work

Every change, big or small, goes through the same loop. It is the same loop professional software
teams use, and it maps closely to engineering change control:

| Engineering | Here |
|---|---|
| Requirement / change request | **Issue** |
| Engineering change order | **Pull request (PR)** |
| Design review and sign-off | **Code review** and **approval** |
| Drawing revisions | **Branches** and **commits** in git |
| Bench test | **Build check** (automatic) + test on a real display |
| Release to production | **Tagged release**, delivered to every display over Wi-Fi |

## The loop

1. **Issue.** Someone describes a problem or a wish using the *Feature request* or *Bug report*
   form. Good issues say what, why, and how we will know it's done (acceptance criteria).
2. **Pick it up.** Whoever works on it assigns themselves (or Claude), so nobody duplicates work.
3. **Branch.** Work happens on a branch, never directly on `main`. Name it after you and the
   change: `yourname/qualifying-grid`, `claude/fix-countdown`.
4. **Commit.** Small commits with messages that say *why*, not just what:
   `Show qualifying grid until the race starts` beats `update ui.cpp`.
5. **Pull request.** Push the branch and open a PR. Write `Fixes #12` in the description so the
   issue closes when the PR merges. The template asks how you tested it. Answer honestly.
6. **Build check.** GitHub compiles the firmware for every board. A red ✗ means something no
   longer builds. Click *Details* to see the error. Fix it before asking for review.
7. **Review.** Someone else reads the change (*Files changed* tab), comments on lines, asks
   questions, and either *Approves* or *Requests changes*. The author answers every comment.
8. **Test on hardware.** Flash the PR's build to a real display and check the acceptance criteria.
   The build check keeps the firmware for each PR: *Checks → Build check → Summary → Artifacts*.
9. **Merge.** When it's approved, tested and green, merge it into `main`. Delete the branch.
10. **Release.** When `main` has something worth shipping, tag a version. Every display updates
    itself overnight.

## Definition of done

- [ ] Does what the issue's acceptance criteria say
- [ ] Builds for every board (green check)
- [ ] Tested on the 7" and, for screen changes, the 9"
- [ ] Reviewed and approved by someone who didn't write it
- [ ] No passwords, Wi-Fi details or tokens anywhere in the change

## Reviewing

- Review the change, not the person. Ask questions: "What happens if the API is down here?"
- Say what's good, too.
- "Approve" means *I'd be comfortable if this shipped to every display tonight.*
- You don't have to understand every line to review well. Asking "what does this part do?" is a
  real contribution: if it's hard to explain, it's probably worth simplifying or commenting.

## Working with Claude

Claude can write code, but **the person who opens the PR owns it**. Before you open one:

- Read the diff yourself. Ask Claude to explain anything you don't follow.
- Ask for a plan before a big change, and push back if it's more than the issue needs.
- Build it, flash it and look at it. "Claude said it works" is not a test.

## Labels

| Label | Meaning |
|---|---|
| `enhancement` / `bug` | Set by the issue forms |
| `good first issue` | Small and self-contained: a good one to learn on |
| `area: screens` / `area: data` / `area: hardware` | Which part of the code (see `docs/ARCHITECTURE.md`) |
| `needs hardware test` | Built and reviewed, waiting for someone to try it on a display |
| `question` | Needs a decision or more information before work starts |

## Secrets

`include/test_config.h` holds Wi-Fi details for the test board and is ignored by git. Never
commit passwords, tokens or Wi-Fi details. This repository is public. If one slips in, say so
straight away: it has to be changed, not just deleted from the code.
