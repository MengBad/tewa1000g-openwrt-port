# 完整 OpenWrt 功能实现方案（最优方案）

> 目标：**完整 OpenWrt 功能 + GPON 光口 + LuCI 管理 + 反制运营商**
> 分析日期：2026-12-01
> 核心洞察：**可以给原厂内核"补装"缺失模块**

---

## 一、实测发现的关键突破口

### 1.1 原厂内核的"开放程度"实测

```
CONFIG_MODULES=y                  ← 支持加载模块
CONFIG_MODULE_UNLOAD=y            ← 支持卸载
# CONFIG_MODVERSIONS is not set   ← ★不校验符号CRC★
# CONFIG_MODULE_SIG is not set    ← ★不校验签名★
CONFIG_LOCALVERSION=""            ← 版本字符串干净
CONFIG_SMP=y, CONFIG_PREEMPT=y    ← 与原厂模块匹配
```

**这意味着：只要编译出 vermagic 匹配的模块，就能装进原厂内核。**

### 1.2 原厂内核已有的能力（够用）

| 能力 | 状态 | 说明 |
|---|---|---|
| overlayfs | ✅ | 可做 overlay rootfs |
| namespaces（全 6 种） | ✅ | 容器/隔离可用 |
| cgroups（CPU/MEM/DEV） | ✅ | 资源控制可用 |
| veth / macvlan / bridge | ✅ | 容器网络可用 |
| FUSE | ✅ | 用户态文件系统可用 |
| iptables（IPv4/IPv6） | ✅ 模块 | fw3 防火墙可用 |
| PPP/PPPoE | ✅ | 拨号可用 |
| VLAN 802.1Q | ✅ | VLAN 可用 |
| HTB 队列 | ✅ | 基础 QoS 可用 |
| 块设备 loop | ✅ | 镜像挂载可用 |

### 1.3 原厂内核缺失的能力（可补装）

| 缺失 | 影响 | 能否自编译补 |
|---|---|---|
| `CONFIG_TUN` | VPN（OpenVPN/WireGuard） | ✅ **能**（标准驱动） |
| `CONFIG_NF_TABLES` | fw4 新防火墙 | ✅ **能**（标准模块） |
| `CONFIG_BPF_SYSCALL` | 部分工具/分流 | ⚠️ 需内核编译选项 |
| `CONFIG_NET_SCH_CAKE` | SQM 高级 QoS | ✅ **能**（标准模块） |
| `CONFIG_BRIDGE_VLAN_FILTERING` | 高级桥接 VLAN | ✅ **能** |
| `CONFIG_NET_EMATCH` | 高级流量分类 | ✅ **能** |
| WireGuard | VPN | ✅ **能**（4.1 有 backport） |
| EXT4 | USB 存储 | ✅ **能** |
| NFS/CIFS | 网络存储 | ✅ **能** |

**关键：这些都是标准 Linux 模块，源码在 kernel.org，只要有 4.1.51 源码就能编译。**

---

## 二、最优方案：三层架构

### 2.1 架构图

```
┌─────────────────────────────────────────────────────────────┐
│  LuCI 管理界面（完整 OpenWrt 体验）                          │
│  ├── 状态：概览 / 防火墙 / 路由 / 系统日志                   │
│  ├── 网络：接口 / DHCP / DNS / 静态路由 / 无线               │
│  ├── 防火墙：区域 / 规则 / 端口转发 / NAT                    │
│  ├── 服务：SSH / DHCP / DNS / 各种 opkg 服务                │
│  ├── ★ GPON：光功率 / 注册状态 / LOID / 业务通道            │
│  └── ★ 运营商：TR069开关 / ACS地址 / VLAN / 一键反制        │
├─────────────────────────────────────────────────────────────┤
│  OpenWrt 用户态（原生，非容器）                              │
│  procd / uci / opkg / netifd / ubus / dnsmasq / dropbear    │
│  fw3（老版防火墙，兼容 4.1 内核）/ odhcpd / LuCI             │
├─────────────────────────────────────────────────────────────┤
│  原厂 Linux 4.1.51 内核（不动）+ 补装标准模块               │
│  ├── 原厂闭源：bcmgpon / ngponstack / rdpa / bdmf ...       │
│  │              ↓ GPON 光口 ✅                               │
│  └── 补装开源：tun.ko / nf_tables.ko / sch_cake.ko / ...    │
│                 ↓ VPN / 新防火墙 / SQM                      │
└─────────────────────────────────────────────────────────────┘
```

### 2.2 为什么这是最优

| 目标 | 达成 |
|---|---|
| **完整 OpenWrt 功能** | ✅ LuCI + opkg + uci + 全部服务 |
| **GPON 光口** | ✅ 原厂模块不动 |
| **VPN 支持** | ✅ 补装 tun.ko + wireguard.ko |
| **现代防火墙** | ✅ 补装 nf_tables，或用 fw3 |
| **SQM QoS** | ✅ 补装 sch_cake.ko |
| **反制运营商** | ✅ LuCI 页面控制 |
| **风险** | 低（A/B 双系统，可回滚） |

---

## 三、补装内核模块的技术路径

### 3.1 核心原理

```
原厂内核 4.1.51（vermagic: 4.1.51 SMP preempt mod_unload aarch64）
  ↓ 只要编译出的 .ko 的 vermagic 一致
  ↓ 且调用的符号内核有导出
就能 insmod 加载
```

### 3.2 需要什么

| 项目 | 状态 |
|---|---|
| 内核源码 4.1.51 | ⬜ 从 kernel.org 下载（**标准源码**） |
| 原厂 .config | ✅ 已有（79KB） |
| 交叉编译工具链 | ⬜ aarch64-linux-gnu-gcc 5.5.0（**版本要匹配**） |
| 内核头文件 | 🟡 从源码生成（`make modules_prepare`） |

### 3.3 关键难点：vermagic 精确匹配

原厂 vermagic：
```
4.1.51 SMP preempt mod_unload aarch64
```

自己编译时设置：
```bash
# .config
CONFIG_LOCALVERSION=""          # 必须空
CONFIG_SMP=y                    # 必须开
CONFIG_PREEMPT=y                # 必须开
CONFIG_MODULE_UNLOAD=y          # 必须开
```

编译后 vermagic 自动生成：
```
4.1.51 SMP preempt mod_unload aarch64   ✅ 一致
```

**注意**：如果编译器版本不同，vermagic 里可能多出 `modversions` 或其他字段。需要严格对照。

### 3.4 编译步骤

```bash
# 1. 准备源码
wget https://cdn.kernel.org/pub/linux/kernel/v4.x/linux-4.1.51.tar.xz
tar xf linux-4.1.51.tar.xz
cd linux-4.1.51

# 2. 用原厂配置
cp /path/to/B1_config_gz.txt .config

# 3. 工具链
export CROSS_COMPILE=aarch64-linux-gnu-
export ARCH=arm64

# 4. 准备（生成头文件、Module.symvers）
make olddefconfig
make modules_prepare

# 5. ★关键：Module.symvers 需要内核的符号表
# 原厂内核没给我们 Module.symvers
# 解决方案：从 /proc/kallsyms 提取符号，手工构造
# （或者：只编译不依赖其他内核模块的驱动）

# 6. 编译需要的模块
make M=drivers/net/tun modules          # tun.ko
make M=net/netfilter/nf_tables modules  # nf_tables.ko
make M=net/sched modules                # sch_cake.ko
```

### 3.5 Module.symvers 问题（关键技术点）

**问题**：编译模块需要 `Module.symvers`（内核导出符号的 CRC 表）。原厂没提供。

**但原厂内核 `CONFIG_MODVERSIONS` 是关的！** 这意味着：
```
模块加载时不校验符号 CRC
只需要符号名存在
```

**所以**：
- 不需要精确的 Module.symvers
- 只要模块调用的符号在内核 `export_symbol` 里就行
- 可以用 `KBUILD_MODPOST_WARN=1` 忽略警告

```bash
make M=drivers/net/tun modules KBUILD_MODPOST_WARN=1
```

---

## 四、分阶段实施计划

### 阶段 1：验证 rootfs 可行性（1 周）

```bash
# 用 LXC 快速验证（探路，不是最终方案）
lxc-create -n owrt-test -t none
tar xf openwrt-18.06-armvirt-rootfs.tar.gz -C /var/lib/lxc/owrt-test/rootfs/
lxc-start -n owrt-test -F
lxc-attach -n owrt-test
# 验证：能进 shell、opkg update 成功
```

**目的**：确认 OpenWrt 用户态能在 4.1.51 内核跑。1 天出结果。

### 阶段 2：补装内核模块（1-2 周）

```bash
# 1. 编译 tun.ko（VPN 必需）
# 2. 编译 nf_tables.ko（新防火墙）
# 3. 编译 sch_cake.ko（SQM）
# 4. 编译 wireguard.ko（VPN）
# 5. 逐个 insmod 测试
```

**风险**：低（加载失败不会损坏系统）

### 阶段 3：构建原生 rootfs（2 周）

```bash
# OpenWrt 18.06 ImageBuilder
make image PROFILE=Default PACKAGES="\
  base-files libc busybox procd opkg uci netifd ubus \
  dnsmasq firewall odhcpd dropbear \
  luci luci-base luci-mod-admin-full luci-theme-bootstrap \
  iptables kmod-ipt-core \
"
```

### 阶段 4：集成 + 写入（1 周）

```bash
# 1. 集成原厂模块 + 补装模块到 rootfs
# 2. 写入 mtd1（A/B 双系统）
# 3. CFE 切 Boot image = 1
# 4. 启动测试
```

### 阶段 5：LuCI GPON 页面（1 周）

```lua
-- controller/gpon.lua    路由
-- model/cbi/gpon/*.lua   表单
-- view/gpon/*.htm        模板
```

### 阶段 6：反制运营商（3 天）

```bash
# LuCI 加"运营商配置"页
# 一键禁 ITMS / 改 ACS / 关 SNMP
```

**总时间：5-7 周**

---

## 五、LuCI GPON 管理页完整设计

### 5.1 文件结构

```
/usr/lib/lua/luci/
├── controller/
│   └── gpon.lua                    # 路由入口
├── model/cbi/gpon/
│   ├── status.lua                  # 状态页（只读）
│   ├── config.lua                  # 配置页（LOID等）
│   └── operator.lua                # 运营商页
└── view/gpon/
    ├── status.htm                  # 状态模板
    └── overview.htm                # 概览
```

### 5.2 controller/gpon.lua

```lua
module("luci.controller.gpon", package.seeall)

function index()
    if not nixio.fs.access("/proc/ploam/status") then
        return
    end

    entry({"admin", "status", "gpon"},
          alias("admin", "status", "gpon", "status"),
          _("GPON 光口"), 60).dependent = false

    entry({"admin", "status", "gpon", "status"},
          template("gpon/status"),
          _("光口状态"), 10)

    entry({"admin", "network", "operator"},
          cbi("gpon/operator"),
          _("运营商配置"), 70)
end
```

### 5.3 model/cbi/gpon/status.lua（状态页）

```lua
local fs   = require "nixio.fs"
local util = require "luci.util"
local sys  = require "luci.sys"

local m, s, o

m = Map("gpon", translate("GPON 光口状态"))
m.redirect = luci.dispatcher.build_url("admin/status/gpon/status")

-- 光模块信息
s = m:section(TypedSection, "optic", translate("光模块信息"))
s.anonymous = true
s.addremove = false

function s.parse(self)
    -- 调用原厂工具
    local ponstat = util.exec("cqct_ponstat 2>/dev/null") or ""
    local rx, tx, temp, volt = "N/A", "N/A", "N/A", "N/A"

    for k, v in ponstat:gmatch("(%w+)=([%d%.%-]+)") do
        if k == "RxPower" then rx = v
        elseif k == "TxPower" then tx = v
        elseif k == "Temperature" then temp = v
        elseif k == "SupplyVottage" then volt = v
        end
    end

    o = s:option(DummyValue, "_rx", translate("收光功率"))
    o.rawhtml = true
    o.value = format_power(rx)

    o = s:option(DummyValue, "_tx", translate("发光功率"))
    o.rawhtml = true
    o.value = format_power(tx)

    o = s:option(DummyValue, "_temp", translate("温度"))
    o.value = temp .. " ℃"

    o = s:option(DummyValue, "_volt", translate("电压"))
    o.value = volt .. " mV"
end

function format_power(v)
    local n = tonumber(v)
    if not n then return translate("未知") end
    -- 原厂返回原始 ADC 值，需换算（示例）
    local dbm = n / 1000
    local color = "green"
    if dbm < -27 or dbm > -8 then color = "red"
    elseif dbm < -25 or dbm > -10 then color = "orange" end
    return string.format('<span style="color:%s;font-weight:bold">%.2f dBm</span>', color, dbm)
end

-- PON 注册信息
s = m:section(TypedSection, "pon", translate("PON 注册"))
s.anonymous = true
s.addremove = false

function s.parse(self)
    local ploam = fs.readfile("/proc/ploam/status") or ""
    local loid  = util.exec("gdct_getloid 2>/dev/null") or ""
    local state = ploam:match("state[%s:=]+([%w_]+)") or "未知"

    o = s:option(DummyValue, "_state", translate("注册状态"))
    o.rawhtml = true
    if state:find("O5") or state:find("OPERATION") then
        o.value = '<span style="color:green;font-weight:bold">✅ 已注册 (O5)</span>'
    else
        o.value = '<span style="color:red">' .. state .. '</span>'
    end

    o = s:option(DummyValue, "_loid", translate("逻辑ID"))
    o.value = loid:gsub("%s+$", "")
end

return m
```

### 5.4 model/cbi/gpon/operator.lua（反制运营商）

```lua
local m, s, o

m = Map("gpon_operator", translate("运营商配置"),
        translate("控制 ITMS/TR069 远程管理，防止运营商干预"))

-- ITMS 控制
s = m:section(TypedSection, "itms", translate("ITMS / TR069 远程管理"))
s.anonymous = true

o = s:option(Flag, "enabled", translate("启用 ITMS"),
             translate("关闭后运营商无法远程修改配置"))
o.default = "0"
o.rmempty = false

o = s:option(Value, "acs_url", translate("ACS 服务器地址"),
             translate("可改为本地地址以拦截上报"))
o.default = "http://127.0.0.1:9090"
o:depends("enabled", "1")

o = s:option(ListValue, "inform_interval", translate("上报周期"))
o:value("0", translate("禁用"))
o:value("300", "5 分钟")
o:value("3600", "1 小时")
o.default = "0"

-- DNS 防护
s = m:section(TypedSection, "dns", translate("DNS 劫持防护"))
s.anonymous = true

o = s:option(Flag, "force_local", translate("强制本地 DNS"),
             translate("所有 DNS 查询走本地，防止运营商劫持"))
o.default = "1"

o = s:option(Flag, "doh_enabled", translate("启用 DoH"),
             translate("加密 DNS，防止明文劫持"))
o.default = "0"

-- 端口关闭
s = m:section(TypedSection, "ports", translate("远程管理端口"))
s.anonymous = true

o = s:option(Flag, "disable_tr069", translate("禁用 TR069 端口"), "")
o.default = "1"
o = s:option(Flag, "disable_snmp", translate("禁用 SNMP"), "")
o.default = "1"
o = s:option(Flag, "disable_telnet_wan", translate("禁用 WAN 侧 Telnet"), "")
o.default = "1"

-- 一键操作
s = m:section(TypedSection, "action", translate("快速操作"))
s.anonymous = true

o = s:option(Button, "_block", translate("一键屏蔽运营商"))
o.inputtitle = translate("执行")
o.inputstyle = "apply"
function o.write(self, section)
    -- 执行屏蔽脚本
    luci.sys.call("/usr/libexec/gpon-block-operator.sh")
    luci.http.redirect(luci.dispatcher.build_url("admin/network/operator"))
end

return m
```

### 5.5 状态页模板 view/gpon/status.htm

```html
<%+header%>

<h2 name="content"><%:GPON 光口状态%></h2>

<div class="cbi-map">
  <fieldset class="cbi-section">
    <legend><%:光模块信息%></legend>
    <div class="cbi-section-node">
      <table class="table">
        <tr><td width="30%"><%:收光功率%></td><td><%=rx_power%></td></tr>
        <tr><td><%:发光功率%></td><td><%=tx_power%></td></tr>
        <tr><td><%:温度%></td><td><%=temperature%></td></tr>
        <tr><td><%:电压%></td><td><%=voltage%></td></tr>
      </table>
    </div>
  </fieldset>

  <fieldset class="cbi-section">
    <legend><%:PON 注册%></legend>
    <div class="cbi-section-node">
      <table class="table">
        <tr><td width="30%"><%:注册状态%></td><td><%=reg_state%></td></tr>
        <tr><td><%:逻辑ID%></td><td><%=loid%></td></tr>
        <tr><td><%:ONU序列号%></td><td><%=onu_sn%></td></tr>
      </table>
    </div>
  </fieldset>
</div>

<%+footer%>
```

---

## 六、为什么这个方案优于其他

| 方案 | OpenWrt完整度 | GPON | VPN | 新防火墙 | 时间 | 风险 |
|---|---|---|---|---|---|---|
| **本方案**（原厂内核+补模块+rootfs） | ✅ 95% | ✅ | ✅ | ✅ | 5-7周 | 低 |
| LXC 容器 | ⚠️ 60% | ✅ | ⚠️ | ❌ | 1-2天 | 零 |
| 混合主线内核 | ✅ 100% | ❌ 需重写44符号 | ✅ | ✅ | 6-12月 | 极高 |
| 买 OpenWrt 路由 | ✅ 100% | ❌ 无光口 | ✅ | ✅ | 10分钟 | 零 |

**本方案是"GPON + 完整 OpenWrt"的最优解。**

---

## 七、立即行动

### 今天
1. ⬜ 提交方案文档到 GitHub
2. ⬜ 下载 linux-4.1.51 源码
3. ⬜ 验证 LXC 能起 OpenWrt rootfs

### 本周
4. ⬜ 编译 tun.ko / nf_tables.ko / sch_cake.ko
5. ⬜ 测试 insmod 加载

### 下周
6. ⬜ 构建 OpenWrt 18.06 rootfs
7. ⬜ 写 LuCI GPON 页面

---

## 八、风险与回滚

| 风险 | 对策 |
|---|---|
| 补装模块加载失败 | insmod 失败不影响系统，逐个试 |
| rootfs 启动失败 | A/B 双系统，CFE 切回 mtd0 |
| vermagic 不匹配 | 严格按 .config 编译，用 `modinfo` 验证 |
| GPON 不工作 | 原厂模块不动，只是换了 rootfs |
