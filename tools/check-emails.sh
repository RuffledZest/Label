#!/bin/sh
# Keeps personal email addresses out of Label's commits (owner, 9 Dec 2026). Commits that are
# already in the history stay as they are; new ones must use a GitHub noreply address, which
# you can find at https://github.com/settings/emails (the "...@users.noreply.github.com" one).
#
#   tools/check-emails.sh                 check the commits on this branch that main doesn't have
#   tools/check-emails.sh <range>         check a range, e.g. origin/main..HEAD
#   tools/check-emails.sh --identity      check who the next commit will be from (pre-commit hook)
#   tools/check-emails.sh --message FILE  check a commit message (commit-msg hook)
#
# Turn the hooks on once per clone:  git config core.hooksPath .githooks

allowed='(@users\.noreply\.github\.com|^noreply@github\.com|^noreply@anthropic\.com)$'
email_re='[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}'
fix="Use your GitHub noreply address: git config user.email \"<id>+<login>@users.noreply.github.com\" (see https://github.com/settings/emails)."

bad() { printf '%s\n' "$@" | grep -E -o "$email_re" | grep -E -v "$allowed" | sort -u | tr '\n' ' '; }

case "$1" in
  --identity)
    found=$(bad "$(git var GIT_AUTHOR_IDENT)" "$(git var GIT_COMMITTER_IDENT)")
    if [ -n "$found" ]; then
      echo "Commit refused: it would be signed with a personal email ($found)." >&2
      echo "$fix" >&2
      exit 1
    fi ;;
  --message)
    # Skip the comment lines git adds to the message template.
    found=$(grep -v '^#' "$2" | grep -E -o "$email_re" | grep -E -v "$allowed" | sort -u | tr '\n' ' ')
    if [ -n "$found" ]; then
      echo "Commit refused: the message contains a personal email ($found)." >&2
      echo "Co-authors can be credited with their noreply address instead." >&2
      exit 1
    fi ;;
  *)
    range=${1:-origin/main..HEAD}
    status=0
    for c in $(git rev-list "$range"); do
      found=$(bad "$(git show -s --format='%ae%n%ce%n%B' "$c")")
      if [ -n "$found" ]; then
        echo "$(git show -s --format='%h %s' "$c")" >&2
        echo "  personal email: $found" >&2
        status=1
      fi
    done
    if [ $status -ne 0 ]; then
      echo "Fix before opening the PR: $fix" >&2
      echo "Then rewrite only this branch's commits, e.g. git rebase -r <base> --exec 'git commit --amend --no-edit --reset-author'." >&2
    else
      echo "No personal emails in $range."
    fi
    exit $status ;;
esac
