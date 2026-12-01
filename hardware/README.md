# 硬件原始数据

| 文件 | 内容 | 大小 |
|---|---|---|
| `kernel_config.txt` | **完整内核 .config** | 79KB |
| `vermagic.txt` | 全模块 ABI 指纹 | 1.6KB |
| `lsmod.txt` | 运行中模块列表 | 6.4KB |
| `kallsyms_gpon.txt` | GPON 相关符号 | 18KB |
| `iomem.txt` | 内存映射 | 871B |
| `interrupts.txt` | 中断分配 | 2.3KB |
| `net_devices.txt` | 网络设备详情 | 10KB |
| `device_tree.txt` | 设备树结构 | 2.1KB |
| `mtd.txt` | Flash 分区表 | 632B |
| `ubiinfo.txt` | UBI 卷信息 | 4.2KB |
| `cpuinfo.txt` | CPU 信息 | 450B |
| `initd_services.txt` | 启动服务列表 | 351B |
| `lxc_checkconfig.txt` | LXC 能力验证 | 1.2KB |

## 关键结论
- 内核配置完整（79KB）→ 理论上可编译匹配内核
- LXC 全部 enabled → 容器方案可行
- 36 个模块 vermagic 一致 → ABI 统一
