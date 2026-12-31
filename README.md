<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/MinnowVM-D1-Dark.svg">
    <img src="assets/MinnowVM-A1-Light.svg" width="132" alt="MinnowVM">
  </picture>
</p>

# MinnowVM

MinnowVM 是用 C++20 编写的虚拟机运行器，默认使用自研单核 RV32IMA 整机解释器，可选 QEMU x86_64 后端。它直接执行客机指令，在没有 KVM 的 Linux 宿主上也能启动 RISC-V NOMMU Linux。可以独立使用，也可以由 [ReefVirt](https://github.com/sinxy-sai/ReefVirt) 托管，接入 [ShoalStack](https://github.com/sinxy-sai/ShoalStack)。

## 三分钟试跑

需要小端 Linux、GNU Make 和支持 C++20 的编译器。开发环境使用 GCC 14。构建过程不下载镜像，无需 RISC-V 交叉工具链。

```bash
make -j2
make test
truncate -s 4M build/demo.raw
printf 'hello #!\n' | build/minnowvm --kernel build/harbor.bin --disk build/demo.raw
printf 'again #!\n' | build/minnowvm --kernel build/harbor.bin --disk build/demo.raw
```

预期两次输出分别包含 `hello 1` 和 `again 2`。Harbor 的指令由 [examples/harbor.cpp](examples/harbor.cpp) 生成。客机通过 UART 回显输入，把启动计数写在数据盘第一个扇区。请使用空白测试盘。

| 输入 | Harbor 的行为 |
| --- | --- |
| `#` | 输出启动计数的个位数 |
| `@` | 发送一个广播帧。同一 ReefVirt 节点、项目和虚拟网络上的其他 Harbor 实例显示 `[network] ping` |
| `!` | 写入关机寄存器并退出 |

## 启动 Linux

已验证来自 [cnlohr/mini-rv32ima-images](https://github.com/cnlohr/mini-rv32ima-images) 的 Linux 6.1.14 RV32 NOMMU 测试镜像。它包含 initramfs。镜像属于上游项目，仓库中未打包该二进制文件。以下命令只适合本地实验，启动的是无密码的客机 shell。

```bash
curl -fL https://raw.githubusercontent.com/cnlohr/mini-rv32ima-images/master/images/linux-6.1.14-rv32nommu-cnl-1.zip -o build/linux.zip
echo 'add651195348b538c309becb39c5f8ef4f9d15ec275a2954b02016fc38091393  build/linux.zip' | sha256sum -c -
unzip -p build/linux.zip Image > build/Image
build/minnowvm --kernel build/Image --memory 64 --bootargs 'console=ttyS0 rdinit=/bin/sh'
```

出现 `~ #` 后输入 `uname -a` 并回车。结果中应有 `6.1.14` 和 `riscv32 GNU/Linux`。按 Ctrl+C 退出宿主进程。串口使用标准输入和输出，保留宿主终端原有的行缓冲设置。

## 机器约定

- [CPU](src/cpu.cpp) 支持整数、乘除法、原子操作、M/U 模式、常用 CSR、同步异常、定时器和软件中断。未实现的指令会触发非法指令异常。无陷阱入口时进程报错退出。
- [设备树](src/fdt.cpp) 在启动时根据 RAM 和命令行生成。`a0` 为 hart 0，`a1` 为 DTB 地址。`--dtb FILE` 可指定自己的完整设备树并取代内置引导参数。
- [主板](src/board.cpp) 的可用地址如下。设备寄存器按小端对齐访问。

| 地址 | 功能 |
| --- | --- |
| `0x80000000` | RAM 起点与复位 PC。`--memory` 接受 2 至 512 MiB，默认 64。加载平坦二进制文件，顶部预留 DTB |
| `0x00100000` | 写 `0x5555` 或 `0x7777` 退出进程 |
| `0x02000000` | CLINT。MSIP 偏移 0，mtimecmp 偏移 `0x4000`，mtime 偏移 `0xbff8`。时基 10 MHz |
| `0x10000000` | 轮询式 16550 UART 子集 |
| `0x10001000` | 可选原始盘，读偏移 0 得扇区数，偏移 4 选 LBA，偏移 8 写 1/2/3 读盘、写盘或同步，读回 0 表示成功。512 字节缓冲区偏移 `0x200` |
| `0x10002000` | 可选数据报端口。偏移 0 表示是否连接。写偏移 4 发送指定长度，偏移 8 读待收长度并写任意值确认。发送与接收缓冲区分别在 `0x200`、`0x800`，上限 1536 字节 |

`--disk FILE` 要求可写、非空且按 512 字节对齐的普通文件。打开后持有独占锁。`--net-fd N` 指向宿主已连接的 Unix 数据报文件描述符。`--managed` 在 Linux 监管进程退出时结束自身。`--max-steps N` 设定执行步数预算，耗尽时退出码为 124。需要限制墙钟时间时另用 `timeout`。

## 适用范围

这是用于研究和可信镜像实验的机器模型。自研 RV32 引擎没有 S 模式、地址转换、浮点、压缩指令或 SMP 支持，也不提供 QEMU 命令行兼容层。磁盘和网卡是本项目的简化 MMIO 设备，Harbor 可使用它们，上述 Linux 测试内核没有配套驱动。禁止将模拟器视作不可信代码的安全隔离边界。

图标保留在 [assets](assets)、[png](png) 和 [backgrounds](backgrounds)，[预览浅色与深色版本](MinnowVM-Preview.png)。

## 受管 RV32 客机的握手和暂停

从 0.2 起，监管程序可以通过 `--control-fd N` 传入一个已连接、私有的 Unix 流套接字。描述符编号至少为 3，须与数据报端口分开。协议只使用单字节，不解析客机输出。

| 方向 | 字节 | 行为 |
| --- | --- | --- |
| 模拟器 → 监管程序 | `R` | 镜像与设备已加载，首批指令执行完毕且虚拟机仍在运行。操作系统可能仍在引导 |
| 监管程序 → 模拟器 | `P` | 在指令批次边界冻结 CPU、虚拟时钟与设备轮询，返回 `P` |
| 监管程序 → 模拟器 | `C` | 从冻结的客机时间继续运行并返回 `C` |

每条命令均应等待确认再发送下一条。未收到 `R` 就断开表示启动未确认。断开或非法命令会结束进程，包括暂停期间。连接控制通道时，进程使用该连接判断监管程序是否存活。未传入通道时，原有命令行保持可用。只有通过控制通道暂停才能冻结客机时钟。

磁盘读失败时扇区缓冲区清零。同步命令针对整张磁盘，即使此前选中过越界的 LBA，也能独立同步之前的写入。

## 可选 x86_64 和第二块盘

0.3 可调用本机的 qemu-system-x86_64（验证版本 10.0）。x86 的 MMU、多核、VirtIO 设备和迁移协议由 QEMU 提供。使用同版本的 Debian amd64 cloud 内核、模块目录及静态 BusyBox，可用 cpio、gzip、xz 在本地生成测试镜像。示例提供无密码的 root 串口，只用于隔离的实验环境。

```bash
scripts/x86-images.sh /boot/vmlinuz-$KVER /lib/modules/$KVER /bin/busybox build/images
truncate -s 16M build/x86.raw
build/minnowvm --arch x86_64 --memory 256 --cpus 2 --accel auto \
  --kernel build/images/debian.x86 --initrd build/images/debian.initrd --disk build/x86.raw
```

自动模式按 KVM、TCG 的顺序尝试。可指定 `--accel kvm` 禁止回退，或用 `--accel tcg` 在无硬件虚拟化的机器上运行。支持 1 至 16 个 vCPU。串口看到 GUEST-READY 后可检查 /proc/cpuinfo、/dev/vda 和 ip link。独立运行时只有隔离的用户态网卡，网络示例按 ReefVirt 双网卡布置。

x86 模式的 `--net-fd` 使用连接好的流套接字，每帧带四字节网络序长度。第一张卡接入项目网络，第二张卡用隔离的用户网络，受管模式通过 QMP 控制入站转发。传入 `--control-fd` 时等待 QMP 的 qmp_capabilities 和 cont，`--incoming` 另需 migrate-incoming。控制套接字只允许可信监管端访问。

`--data-disk FILE` 在 x86 双盘配置下提供 /dev/vdb，在 RV32 上提供与第一块盘相同的 MMIO 接口，地址为 0x10003000。Harbor 的 `?` 读取第二块盘计数，`+` 改写其首扇区。请只在空白测试盘上使用。

## x86 系统盘与安装介质

仅使用可信的独立镜像。使用独立的可写副本，明确指定磁盘格式，避免自动探测。

```sh
qemu-img create -f qcow2 system.qcow2 20G
cp /usr/share/OVMF/OVMF_VARS_4M.fd ./vars.fd
mkdir -m 700 console
build/minnowvm --arch x86_64 --memory 2048 --cpus 2 \
  --disk system.qcow2 --disk-format qcow2 --iso install.iso \
  --uefi /usr/share/OVMF/OVMF_CODE_4M.fd --uefi-vars vars.fd \
  --vnc "$PWD/console/display" --guest-agent "$PWD/console/qga"
```

首次从光盘启动，安装后再次启动时移除 `--iso`，保留每台机器私有的 VARS。省略两个 UEFI 参数使用 BIOS。已有云盘可直接启动，`--seed FILE` 可附加只读 NoCloud ISO。VNC 与可选的 qemu-guest-agent 仅使用本地套接字，需保护所在目录。原有 `--kernel` 直启和 RV32 路径保留。

### x86 兼容性与进程限制

可用 --machine pc-i440fx-10.0 --cpu-model qemu64 固定机型和 CPU 基线。请先在各节点检查 QEMU 可用机型。host 模型仅允许 --accel kvm。--sandbox 使用 QEMU 的 seccomp 限制，宿主缺少支持时启动失败。--pin-cpus 2,3 限制整个进程及子线程的物理 CPU 集合，若请求与实际可用集合不一致则退出。--disk-iops 2000 给系统盘设置每秒操作数上限。裸 QEMU 默认配置保持不变。

### 专用宿主设备

--numa-nodes 2 平分虚拟 CPU 和内存。宿主拓扑与内存亲和性需另行规划。--hugepages /mnt/huge 要求预先挂载 hugetlbfs 并预留对齐的页。--tap-fds 5:6 使用父进程已打开的同一个多队列 TAP 设备，每队列一个文件描述符，与 --net-fd 互斥。管理员须在外部网桥落实隔离策略。

独占的 --vfio 0000:03:00.1 要求 --accel kvm、IOMMU 及管理员事先绑定的安全设备组。--tpm /run/myvm/swtpm.sock 连接独立的 swtpm 控制套接字，需单独保护与备份状态。TPM 设备本身不启用 Secure Boot。直通、TAP 与 TPM 仅供可信本机启动，禁用迁入，勿通过租户输入指定设备。生产硬件仍需逐项验证。
