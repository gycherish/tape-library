# ADR-0001 底层通道采用原生 SCSI 直通

日期: 2026-07-02。状态: 已接受。

## 背景

访问磁带驱动器与换带机有两条路: 操作系统磁带 API(Linux st 驱动 ioctl、Windows Tape API), 或原生 SCSI 直通(Linux SG_IO、Windows SPTI)自行封装 CDB。换带机没有 OS 高层 API, 无论如何都要直通; 分歧只在驱动器读写路径。

## 决策

驱动器与换带机统一走原生 SCSI 直通, 不使用 OS 磁带 API。

## 理由

- 功能完整性: 分区(FORMAT MEDIUM/MODE 分区页)、MAM(READ ATTRIBUTE)、LOG SENSE 计数器、SPIN/SPOUT 加密预留等需求 M3/M6 能力, st/Tape API 覆盖不全或语义受驱动裁剪; 直通可达 SSC 全集。
- 一致性: 换带机(SMC)必然直通, 驱动器(SSC)同走直通后, 协议层、错误模型、异步模型、测试路径完全统一, 无需维护两套通道。
- 跨平台: SG_IO 与 SPTI 语义高度对应(CDB + 数据 + sense + 超时), 单一 transport 接口即可抽象; 而 st 与 Windows Tape API 语义差异大, 抽象成本反而更高。
- 可测试性: mhvtl 暴露的正是 SCSI 层, 直通路径可被虚拟磁带库端到端覆盖。

## 影响

- 需自行实现并测试 CDB 构造与响应解析(协议层), 这部分工作量最大, 但可纯单元测试覆盖。
- 绕过 st 驱动意味着放弃其内建的缓冲与重试, 相关策略(若需要)由本库显式实现, 行为更可控。
- 设备路径使用 `/dev/sg*` 而非 `/dev/st*`; 文档需向使用者说明。
