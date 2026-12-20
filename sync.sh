#!/bin/sh
# GitHub 同步脚本（带失败重试）
# 用法：在 Git Bash 里执行  sh sync.sh
# 规则：每次版本更新后都要同步；push 失败会写入 .git/sync-pending，
#       下次执行本脚本时先重试，成功后再同步本次改动。

set -u
cd "$(dirname "$0")" || exit 1

PENDING=".git/sync-pending"
REMOTE="origin"
BRANCH="main"

push_all() {
    echo "== 推送到 $REMOTE/$BRANCH =="
    if GIT_TERMINAL_PROMPT=0 git push "$REMOTE" "$BRANCH"; then
        rm -f "$PENDING"
        echo "推送成功"
        return 0
    fi
    echo "推送失败，记录待重试状态到 $PENDING" >&2
    printf 'retry at %s\n' "$(date '+%Y-%m-%d %H:%M:%S')" > "$PENDING"
    return 1
}

# 1) 先重试上次失败的推送
if [ -f "$PENDING" ]; then
    echo "检测到上次同步失败，先重试..."
    push_all || exit 1
fi

# 2) 提交本次改动
if [ -n "$(git status --porcelain)" ]; then
    echo "== 提交本次改动 =="
    git add -A
    msg="${1:-Update pomodoro app}"
    git commit -m "$msg" || { echo "提交失败" >&2; exit 1; }
else
    echo "没有新的改动需要提交"
fi

# 3) 推送
push_all || exit 1

echo "== 最终状态 =="
git status --short
echo "同步完成"
