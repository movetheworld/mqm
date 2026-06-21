# MQM SystemC 仿真工程

MQM（Message Queue Manager）SystemC 仿真：QMU + BPS + PPS + mqm_sched_ram。

## 编译与测试

```bash
./build.sh          # 功能回归 test_mqm
./build_business.sh # GTest 业务测试 test_mqm_business
```

## 首次推送到 GitHub

GitHub 已不支持账号密码推送，请先配置认证：

```bash
./scripts/setup_github_push.sh
```

按脚本提示将 SSH 公钥添加到 GitHub，或执行 `gh auth login` 后推送。
