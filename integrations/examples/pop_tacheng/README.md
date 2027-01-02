# 潘德 + 她城 极薄闭源 `.txt` 适配器样板 (`pop_tacheng`)

本目录是 `wse2-inventory-overhaul` 新三层架构的真实模组落地样板，面向潘德 + 她城（PoP 3.9.5 增强版）闭源文本适配。

## 三层职责划分

1. **公共 C++ / Lua 引擎层**（仓库根目录 `src/`、`lua/wse2_inv/`）
   提供动态库存 opcode (`4000..4013`)、公共业务逻辑 (`compat` / `mobility` / `food` / `economy` / `bazaar` / `queues` / `consumables`)、配置 Schema 默认值以及中英文核心词条 (`lua/wse2_inv/lang/{en,cns}/core.csv`)。
2. **模组私有 Lua 层**（本目录 `lua/wse2_inv_pop/`）
   包含模组独有的符号映射与配置 (`config.lua`)、自动提取出的 `config_generated.lua`、三家工匠队列定义 (`queues_pop.lua`)、偷货兼容 hook (`steal_goods.lua`)、任务文本 handler (`init.lua`) 以及模组专属多语言词条 (`lang/{en,cns}/pop_tacheng.csv`)。
3. **极薄闭源 `.txt` 挂接层**（本目录 `adapter.py` + `patch.py`）
   不新增任何 `scripts.txt` 脚本、不新增任何 `strings.txt` 字符串、不改动 `module.ini`、不写入 `troop_slot 3800..3899`。注入时自动在模组根目录生成独立的 `<ModDir>/wse2_inv.ini` 声明接入开关（还原时自动清理）；全部 `4013` handler 名称走 `quick_strings.txt` (`qstr`)，全部触发器、简单触发器、菜单项、对话与局部变量均通过 `patcher_core.wb_asm` 的 `find_unique_*` / `extract_unique_local` 唯一定位。

## 常用命令

1. 只读校验（解析往返与全部指纹检查，不修改任何文件）：

```bash
python integrations/examples/pop_tacheng/patch.py verify "<mod_dir>"
```

2. 预演注入（不落盘）：

```bash
python integrations/examples/pop_tacheng/patch.py inject --dry-run "<mod_dir>"
```

3. 正式注入（自动生成原始字节备份与 SHA-256 manifest，支持幂等重放）：

```bash
python integrations/examples/pop_tacheng/patch.py inject "<mod_dir>"
```

4. 查看状态：

```bash
python integrations/examples/pop_tacheng/patch.py status "<mod_dir>"
```

5. 无损还原（逐字节恢复原文件、删除新建 `lua/` 文件及空目录并校验 SHA-256）：

```bash
python integrations/examples/pop_tacheng/patch.py restore "<mod_dir>"
```

## 自动化测试

使用环境变量 `POP_TACHENG_MOD_DIR` 指定真实模组目录（测试会自动复制到临时目录操作，绝不修改原始目录；未设置时优雅跳过实模组用例）：

```bash
POP_TACHENG_MOD_DIR="<path_to_mod>" uv run --with lupa python integrations/examples/pop_tacheng/tests/test_pop_tacheng_patch.py
```

## 升级新版本模组时的维护步骤

1. 先对新版本目录运行 `verify`，若某条指纹命中数 `!= 1`，会立即抛出 `FingerprintError` 并指出精确锚点名称。
2. `config_generated.lua` 会在 `inject` 时根据目标目录自动重新提取符号表、箱子例外映射与豁免扣粮兵种列表，无需手工维护索引。
3. 如新版本调整了局部变量偏移（例如新增阵营或钝击模式），`extract_unique_local` 会自动适配；只需在 `verify` 通过后重跑测试套件即可确认跨层 handler 契约 100% 匹配。
