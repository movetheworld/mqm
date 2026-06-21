#!/usr/bin/env bash
# 修复 WSL 下 git push 认证失败：绕过损坏的 /etc/ssh/ssh_config，并配置 SSH 远程。
set -euo pipefail
cd "$(dirname "$0")/.."

echo "==> 配置本仓库 Git SSH（绕过系统 ssh_config 中的无效选项）"
git config --local core.sshCommand "ssh -F /dev/null -o StrictHostKeyChecking=accept-new"

if git remote get-url origin 2>/dev/null | grep -q '^https://'; then
  origin_url="$(git remote get-url origin)"
  # https://github.com/user/repo.git -> git@github.com:user/repo.git
  ssh_url="$(echo "$origin_url" | sed -E 's#https://github.com/(.+)\.git#git@github.com:\1.git#')"
  git remote set-url origin "$ssh_url"
  echo "==> 已将 origin 改为 SSH: $ssh_url"
else
  echo "==> origin 已是: $(git remote get-url origin)"
fi

echo
echo "==> 测试 GitHub SSH 连接"
if ssh -F /dev/null -T -o BatchMode=yes git@github.com 2>&1 | grep -qi 'successfully authenticated'; then
  echo "SSH 认证成功，可直接: git push -u origin main"
  exit 0
fi

echo
echo "SSH 尚未配置到 GitHub。请将以下公钥添加到 GitHub → Settings → SSH and GPG keys → New SSH key："
echo
for key in ~/.ssh/id_ed25519.pub ~/.ssh/id_rsa.pub; do
  if [[ -f "$key" ]]; then
    echo "--- $key ---"
    cat "$key"
    echo
  fi
done

echo "添加公钥后执行:"
echo "  ssh -F /dev/null -T git@github.com"
echo "  git add -A && git commit -m \"Initial project\" && git push -u origin main"
echo
echo "或使用 HTTPS + Personal Access Token（代替密码）:"
echo "  gh auth login"
echo "  gh auth setup-git"
echo "  git remote set-url origin https://github.com/movetheworld/mqm.git"
echo "  git push -u origin main"
