# SCSI 命令格式参考

本文档给出磁带库读写所用全部 SCSI 命令的 CDB 与响应/sense 结构的**线格式(wire format)**权威定义, 供实现、审查与排障时对照。

本文以 T10 标准为准: 通用命令与数据格式取自 SPC-4/5, 磁带流命令取自 SSC-3/4, 介质搬运命令取自 SMC-3, 状态字节取自 SAM-5; LTO 特定取值(密度代码、DVCID 扩展等)以 IBM LTO SCSI Reference(GA32-0928)为准。

## 通用约定

CDB(Command Descriptor Block)首字节恒为操作码(operation code), 末字节恒为 CONTROL(本库一律置 0)。本库使用的 CDB 长度有 6、10、12、16 四种。

多字节数值字段一律**大端序**(网络序, 高位在前); 位编号中 bit 7 为最高位、bit 0 为最低位。24 位字段按大端逐字节存放; SPACE 的计数为 24 位**有符号补码**。

分配长度(ALLOCATION LENGTH)是主机为 data-in 预留的字节数, 设备至多回传这么多且只回传完整描述符; 实际传输量由通道回报, 解析时用它裁剪缓冲区。

下表中"位布局"列未列出的位均为保留位(reserved), 本库置 0。

## 驱动器命令(SSC / SPC)

驱动器读写、定位与介质管理命令。以 SSC 命令为主, 其中 INQUIRY、MODE SENSE/SELECT、PREVENT ALLOW 属 SPC 通用命令。

### TEST UNIT READY — 00h(6 字节, SPC)

探测设备是否就绪; 无数据段, 靠状态字节/ sense 判断。

| 字节 | 内容 |
|------|------|
| 0 | 操作码 = 00h |
| 1–4 | 保留 |
| 5 | CONTROL |

本库据其结果推断是否装载磁带: 成功即已就绪; `NOT READY` + ASC 3Ah(介质不存在)判为无介质。

### REWIND — 01h(6 字节, SSC)

倒带至介质起点(BOP)。

| 字节 | 内容 |
|------|------|
| 0 | 操作码 = 01h |
| 1 | bit 0 = IMMED |
| 2–4 | 保留 |
| 5 | CONTROL |

本库取 IMMED = 0(同步等待倒带完成)。

### READ(6) — 08h(6 字节, SSC)

从当前逻辑位置读一条或多条记录。

| 字节 | 内容 |
|------|------|
| 0 | 操作码 = 08h |
| 1 | bit 1 = SILI, bit 0 = FIXED |
| 2–4 | TRANSFER LENGTH(24 位) |
| 5 | CONTROL |

FIXED = 1 时 TRANSFER LENGTH 以"块数"计(需先经 MODE SELECT 设定定长块长), FIXED = 0 时以"字节数"计, 读取单条变长记录。本库据缓存块长自动选择: 变长时长度 = 缓冲区字节数, 定长时长度 = 缓冲区字节数 / 块长。SILI 置 0(不抑制长度不符提示)。

### WRITE(6) — 0Ah(6 字节, SSC)

向当前逻辑位置写一条或多条记录。

| 字节 | 内容 |
|------|------|
| 0 | 操作码 = 0Ah |
| 1 | bit 0 = FIXED |
| 2–4 | TRANSFER LENGTH(24 位) |
| 5 | CONTROL |

FIXED 语义同 READ(6)。

### WRITE FILEMARKS(6) — 10h(6 字节, SSC)

写文件标记(filemark)或设置标记(setmark); COUNT = 0 表示仅将缓冲数据刷入介质而不写标记。

| 字节 | 内容 |
|------|------|
| 0 | 操作码 = 10h |
| 1 | bit 1 = WSMK, bit 0 = IMMED |
| 2–4 | NUMBER OF MARKS(24 位) |
| 5 | CONTROL |

WSMK = 1 写 setmark, = 0 写 filemark。本库 IMMED = 0。

### SPACE(6) — 11h(6 字节, SSC)

按对象类型相对定位; 正数向前、负数向后。

| 字节 | 内容 |
|------|------|
| 0 | 操作码 = 11h |
| 1 | bits 3–0 = CODE |
| 2–4 | COUNT(24 位, 有符号补码) |
| 5 | CONTROL |

CODE 取值:

| CODE | 含义 |
|------|------|
| 0h | 逻辑块(blocks) |
| 1h | 文件标记(filemarks) |
| 2h | 连续文件标记(sequential filemarks) |
| 3h | 数据结尾(end-of-data) |
| 4h | 设置标记(setmarks) |

COUNT 为 24 位补码: 例如 −1 编码为 FF FF FFh。定位到 EOD 时 CODE = 3h、COUNT = 0。

### INQUIRY — 12h(6 字节, SPC)

查询设备标准信息或 VPD 页。

| 字节 | 内容 |
|------|------|
| 0 | 操作码 = 12h |
| 1 | bit 0 = EVPD |
| 2 | PAGE CODE |
| 3–4 | ALLOCATION LENGTH(16 位) |
| 5 | CONTROL |

EVPD = 0 取标准 INQUIRY 数据, 此时 **PAGE CODE 必须为 0**; EVPD = 1 取 PAGE CODE 指定的 VPD 页。本库用两种形态: 标准页(设备类型分类、厂商/型号/版本)与 VPD 页 80h(单元序列号)。响应结构见[标准 INQUIRY 数据](#标准-inquiry-数据)与 [VPD 页](#vpd-页通用结构)。

### MODE SELECT(6) — 15h(6 字节, SPC)

下发模式参数(块长/密度、数据压缩页等)。

| 字节 | 内容 |
|------|------|
| 0 | 操作码 = 15h |
| 1 | bit 4 = PF, bit 0 = SP |
| 2–3 | 保留 |
| 4 | PARAMETER LIST LENGTH |
| 5 | CONTROL |

PF(Page Format)= 1 表示参数按 SPC 标准页格式; SP(Save Pages)= 0 表示不持久化保存。参数列表内容见[MODE 参数列表](#mode-参数头与块描述符)。

### MODE SENSE(6) — 1Ah(6 字节, SPC)

读取模式参数头、块描述符与模式页。

| 字节 | 内容 |
|------|------|
| 0 | 操作码 = 1Ah |
| 1 | bit 3 = DBD |
| 2 | bits 7–6 = PC, bits 5–0 = PAGE CODE |
| 3 | SUBPAGE CODE |
| 4 | ALLOCATION LENGTH |
| 5 | CONTROL |

DBD(Disable Block Descriptors)= 0 表示返回中包含块描述符(本库依赖它读回密度与块长)。PC(Page Control)= 00b 取当前值。PAGE CODE = 3Fh 请求全部页。本库将 PAGE CODE 直接写入 byte 2 低 6 位, PC 恒为 0。

> 注意: byte 2 的高 2 位是 PC, 低 6 位才是 PAGE CODE。传入的页码须落在 00h–3Fh, 高 2 位为 0, 否则会被误当作 PC。

### LOAD UNLOAD — 1Bh(6 字节, SSC)

装载(穿带就绪)或卸载(倒带弹出)介质。

| 字节 | 内容 |
|------|------|
| 0 | 操作码 = 1Bh |
| 1 | bit 0 = IMMED |
| 2–3 | 保留 |
| 4 | bit 3 = HOLD, bit 2 = EOT, bit 1 = RETEN, bit 0 = LOAD |
| 5 | CONTROL |

LOAD = 1 装载, = 0 卸载。本库其余位置 0(不保持、不重张力、不定位 EOT)。

### PREVENT ALLOW MEDIUM REMOVAL — 1Eh(6 字节, SPC)

锁定/解锁介质, 防止使用中被弹出。

| 字节 | 内容 |
|------|------|
| 0 | 操作码 = 1Eh |
| 1–3 | 保留 |
| 4 | bit 0 = PREVENT |
| 5 | CONTROL |

PREVENT = 1 锁定, = 0 解锁。

### READ POSITION — 34h(10 字节, SSC)

读取当前逻辑位置。本库采用长格式(long form), 报告分区、逻辑块号与逻辑文件号。

| 字节 | 内容 |
|------|------|
| 0 | 操作码 = 34h |
| 1 | bits 4–0 = SERVICE ACTION |
| 2–6 | 保留 |
| 7–8 | ALLOCATION LENGTH(仅扩展格式使用) |
| 9 | CONTROL |

SERVICE ACTION 取值:

| SA | 形态 | 返回长度 |
|----|------|---------|
| 00h | 短格式(块) | 20 字节 |
| 01h | 短格式(厂商) | 20 字节 |
| 06h | **长格式**(本库) | 32 字节 |
| 08h | 扩展格式 | 由分配长度定 |

长格式返回固定 32 字节, byte 7–8 保留置 0。响应结构见[READ POSITION 长格式数据](#read-position-长格式数据)。

### REPORT DENSITY SUPPORT — 44h(10 字节, SSC)

报告驱动器支持的密度及每种密度可否写入(WRTOK), 本库据此判定当前介质相对本驱动器的读写兼容性。

| 字节 | 内容 |
|------|------|
| 0 | 操作码 = 44h |
| 1 | bit 1 = MEDIUM TYPE, bit 0 = MEDIA |
| 2–6 | 保留 |
| 7–8 | ALLOCATION LENGTH(16 位) |
| 9 | CONTROL |

MEDIA = 0 报告驱动器支持的全部密度(不限于当前介质类型); 本库 byte 1 置 0。响应结构见[REPORT DENSITY SUPPORT 数据](#report-density-support-数据)。

### LOG SENSE — 4Dh(10 字节, SPC)

读取日志页。本库用它读 Tape Capacity 页(31h)获取介质剩余/最大容量。

| 字节 | 内容 |
|------|------|
| 0 | 操作码 = 4Dh |
| 1 | bit 1 = PPC, bit 0 = SP |
| 2 | bits 7–6 = PC, bits 5–0 = PAGE CODE |
| 3 | SUBPAGE CODE |
| 4 | 保留 |
| 5–6 | PARAMETER POINTER(16 位) |
| 7–8 | ALLOCATION LENGTH(16 位) |
| 9 | CONTROL |

PC(Page Control)= 01b 取当前累计值(cumulative)。本库把 PC(40h)与 PAGE CODE 或在一起写入 byte 2(容量页 31h → 71h), PPC/SP/参数指针/子页置 0。响应结构见[Tape Capacity 日志页数据](#tape-capacity-日志页数据)。

### READ ATTRIBUTE — 8Ch(16 字节, SPC)

读取介质辅助内存(MAM / 卡带存储器)属性, 本库据此取卡带序列号、厂商、生产日期、装载次数, 无需走带。

| 字节 | 内容 |
|------|------|
| 0 | 操作码 = 8Ch |
| 1 | bits 4–0 = SERVICE ACTION |
| 2–3 | ELEMENT ADDRESS |
| 4 | 保留 |
| 5 | LOGICAL VOLUME NUMBER |
| 6 | 保留 |
| 7 | PARTITION NUMBER |
| 8–9 | FIRST ATTRIBUTE IDENTIFIER(16 位) |
| 10–13 | ALLOCATION LENGTH(32 位) |
| 14 | bit 0 = CACHE |
| 15 | CONTROL |

SERVICE ACTION = 00h 取属性值(ATTRIBUTE VALUES)。FIRST ATTRIBUTE IDENTIFIER 指定起始属性号, 设备按号升序返回自该号起的属性; 本库取 0 拉取全部再挑所需。PARTITION、ELEMENT ADDRESS、LVN、CACHE 置 0。字段偏移(SA byte 1、PARTITION byte 7、首属性 byte 8–9、分配长度 byte 10–13)以 sg3_utils(遵 T10 SPC)为准。响应结构见[MAM 属性数据](#mam-属性数据)。

### LOCATE(10) — 2Bh(10 字节, SSC)

绝对定位到指定逻辑块, 可跨分区。只能按块定位, 块号 32 位; 但所有 SSC 驱动器都支持, 而 LOCATE(16) 会被较老的驱动器(如 DLT8000)以 illegal request 拒绝。`drive::locate_to_block` 在块号不超过 32 位时发本命令, 超出才改发 LOCATE(16)。

| 字节 | 内容 |
|------|------|
| 0 | 操作码 = 2Bh |
| 1 | bit 2 = BT, bit 1 = CP, bit 0 = IMMED |
| 2 | 保留 |
| 3–6 | LOGICAL OBJECT IDENTIFIER(块号, 4 字节, 大端) |
| 7 | 保留 |
| 8 | PARTITION |
| 9 | CONTROL |

CP = 1 时定位到 byte 8 的 PARTITION 指定分区; 本库仅在 partition ≠ 0 时置 CP。BT、IMMED 置 0。

### LOCATE(16) — 92h(16 字节, SSC)

绝对定位到指定逻辑对象(块)或逻辑文件, 可跨分区。

| 字节 | 内容 |
|------|------|
| 0 | 操作码 = 92h |
| 1 | bits 4–3 = DEST_TYPE, bit 2 = BT, bit 1 = CP, bit 0 = IMMED |
| 2 | 保留 |
| 3 | PARTITION |
| 4–11 | LOGICAL IDENTIFIER(8 字节, 大端) |
| 12–14 | 保留 |
| 15 | CONTROL |

DEST_TYPE 取值: 000b = 逻辑对象(块号), 001b = 逻辑文件(filemark 计数)。CP(Change Partition)= 1 时定位到 byte 3 的 PARTITION 指定分区; 本库仅在 partition ≠ 0 时置 CP。DEST_TYPE 字段自 bit 3 起(本库以左移 3 位编码), 故"逻辑文件 + 换分区"编码为 08h | 02h = 0Ah。IMMED、BT 置 0。

> DEST_TYPE 在 SSC-3 / IBM LTO 手册中占 bits 4–3。由于本库只用取值 0 与 1, 无论字段宽度视为 2 位还是含更高位, 生成的字节都自 bit 3 起, 结果一致。

## 换带机命令(SMC)

机械臂搬带与盘点命令(SMC)。

### INITIALIZE ELEMENT STATUS — 07h(6 字节, SMC)

令换带机重新物理盘点全部元素。

| 字节 | 内容 |
|------|------|
| 0 | 操作码 = 07h |
| 1–4 | 保留 |
| 5 | CONTROL |

无数据段。若仅需盘点部分范围, 标准另有 INITIALIZE ELEMENT STATUS WITH RANGE(E7h), 本库未用。

### MOVE MEDIUM — A5h(12 字节, SMC)

用指定机械臂把一盘介质从 source 元素搬到 destination 元素。

| 字节 | 内容 |
|------|------|
| 0 | 操作码 = A5h |
| 1 | 保留 |
| 2–3 | MEDIUM TRANSPORT ELEMENT ADDRESS(机械臂) |
| 4–5 | SOURCE ELEMENT ADDRESS |
| 6–7 | DESTINATION ELEMENT ADDRESS |
| 8–9 | 保留 |
| 10 | bit 0 = INVERT |
| 11 | CONTROL |

三个元素地址均为 16 位大端, 取值为 READ ELEMENT STATUS 盘点得到的绝对元素地址。INVERT = 0(不翻面, 单面介质)。

### READ ELEMENT STATUS — B8h(12 字节, SMC)

盘点元素状态: 满/空、条码(卷标)、驱动器设备标识(DVCID)。

| 字节 | 内容 |
|------|------|
| 0 | 操作码 = B8h |
| 1 | bit 4 = VOLTAG, bits 3–0 = ELEMENT TYPE CODE |
| 2–3 | STARTING ELEMENT ADDRESS |
| 4–5 | NUMBER OF ELEMENTS |
| 6 | bit 1 = CURDATA, bit 0 = DVCID |
| 7–9 | ALLOCATION LENGTH(24 位) |
| 10 | 保留 |
| 11 | CONTROL |

ELEMENT TYPE CODE:

| CODE | 元素类型 |
|------|---------|
| 0h | 全部类型(all) |
| 1h | 介质搬运/机械臂(medium transport) |
| 2h | 存储槽(storage) |
| 3h | 导入导出口/邮槽(import/export) |
| 4h | 数据传输/驱动器(data transfer) |

关键位: **VOLTAG = byte 1 bit 4(掩码 10h)**, 置 1 请求卷标(条码); **DVCID = byte 6 bit 0(掩码 01h)**, 置 1 时对数据传输元素返回设备标识; **CURDATA = byte 6 bit 1(掩码 02h)**, 置 1 要求不触发机械动作直接返回缓存数据。这三位的位置由真机抓包印证(例如 `B8 10 …… 03 ……`: byte 1 = 10h 即 VOLTAG, byte 6 = 03h 即 CURDATA+DVCID)。

两种典型用法: 仅建立元素地址拓扑时 type = all、VOLTAG = 0、DVCID = 0; 完整盘点时置 VOLTAG 取条码、置 DVCID 取数据传输元素的驱动器标识。响应结构见[READ ELEMENT STATUS 数据](#read-element-status-数据)。

## 响应与参数数据结构

解析器为纯函数, 输入借用的字节视图, 输出值类型; 越界一律安全退化(返回 `valid = false` 或空列表)。

### 标准 INQUIRY 数据

标准 INQUIRY(EVPD = 0)返回数据, 本库取前 36 字节所需字段:

| 字节 | 字段 |
|------|------|
| 0 | bits 7–5 = PERIPHERAL QUALIFIER, bits 4–0 = PERIPHERAL DEVICE TYPE |
| 1 | bit 7 = RMB(可移除介质) |
| 2 | VERSION |
| 3 | bits 3–0 = RESPONSE DATA FORMAT |
| 4 | ADDITIONAL LENGTH(其后的字节数, = n − 4) |
| 5–7 | 各类能力标志 |
| 8–15 | T10 VENDOR IDENTIFICATION(8 字节 ASCII) |
| 16–31 | PRODUCT IDENTIFICATION(16 字节 ASCII) |
| 32–35 | PRODUCT REVISION LEVEL(4 字节 ASCII) |

设备类型(byte 0 低 5 位)本库识别两类: **01h = 磁带(sequential-access)**、**08h = 介质搬运(medium changer)**; 其余按原始值放行。ASCII 字段去除尾部空格与 NUL 填充。至少需 5 字节(到 ADDITIONAL LENGTH)才判为有效, 到 35 字节才填充厂商/型号/版本。

### VPD 页通用结构

| 字节 | 字段 |
|------|------|
| 0 | PERIPHERAL QUALIFIER / DEVICE TYPE |
| 1 | PAGE CODE |
| 2–3 | PAGE LENGTH(其后内容字节数) |
| 4… | 页内容 |

**VPD 页 80h(单元序列号)**: 页内容即 ASCII 序列号。本库先校验 byte 1 页码为 80h, 再按 PAGE LENGTH 与实际可用长度取较小者截取内容为序列号。

### MODE 参数头与块描述符

MODE SENSE(6) / MODE SELECT(6) 的参数列表以 4 字节头开始:

| 字节 | 字段(MODE SENSE) |
|------|------|
| 0 | MODE DATA LENGTH |
| 1 | MEDIUM TYPE |
| 2 | DEVICE-SPECIFIC PARAMETER(磁带: bit 7 = WP 写保护) |
| 3 | BLOCK DESCRIPTOR LENGTH(BDL) |

> MODE SELECT 的 byte 0(MODE DATA LENGTH)为保留字段, 下发时置 0。

当 BDL ≥ 8 时, 紧随一个 8 字节**块描述符**。磁带(SSC)的块描述符布局与磁盘(SBC)不同, 密度代码在首字节:

| 字节(描述符内) | 字段 |
|------|------|
| 0 | DENSITY CODE(密度代码, 标识介质代次) |
| 1–3 | NUMBER OF BLOCKS |
| 4 | 保留 |
| 5–7 | BLOCK LENGTH(24 位; 0 表示变长记录) |

本库读取: WP = 头 byte 2 bit 7; 密度 = 描述符 byte 0; 块长 = 描述符 byte 5–7。

**改块长的读-改-写**: 因块描述符把密度与块长绑在一起下发, 单独改块长会把密度一并重置。故改块长须先 MODE SENSE 读回当前密度, 再连同新块长一起 MODE SELECT 回写, 使密度原样带回。下发的 12 字节参数列表 = 4 字节头(BDL = 8) + 8 字节块描述符(byte 0 密度、byte 5–7 块长)。

### 数据压缩模式页(0Fh)

MODE SENSE / MODE SELECT 携带的数据压缩页(SSC), 页头 2 字节 + 页体 14 字节, 共 16 字节:

| 字节(页内) | 字段 |
|------|------|
| 0 | bit 7 = PS, bits 5–0 = PAGE CODE = 0Fh |
| 1 | PAGE LENGTH = 0Eh(14) |
| 2 | bit 7 = DCE(压缩使能), bit 6 = DCC(压缩能力) |
| 3 | bit 7 = DDE(解压使能), bits 6–5 = RED |
| 4–7 | COMPRESSION ALGORITHM |
| 8–11 | DECOMPRESSION ALGORITHM |
| 12–15 | 保留 |

本库: 读时在参数列表中(跳过块描述符后)按页码 0Fh 定位, 取 byte 2 bit 7(DCE)判断是否开启; 写时构造"4 字节头(无块描述符)+ 压缩页", 使能则置 DCE 与 DDE。MODE SELECT 下发时 PS 位须为 0。

### READ POSITION 长格式数据

长格式(SA = 06h)返回 32 字节:

| 字节 | 字段 |
|------|------|
| 0 | bit 7 = BOP(分区起点), bit 6 = EOP(分区终点) |
| 1–3 | 保留 |
| 4–7 | PARTITION NUMBER(当前分区) |
| 8–15 | LOGICAL OBJECT NUMBER(逻辑块号) |
| 16–23 | LOGICAL FILE IDENTIFIER(逻辑文件号) |
| 24–31 | LOGICAL SET IDENTIFIER |

本库取 BOP、EOP、分区、块号、文件号; 缓冲区不足 32 字节则返回默认值。

### READ ELEMENT STATUS 数据

返回由"数据头 → 若干页(按元素类型分组)→ 每页若干元素描述符"构成。

**数据头(8 字节)**:

| 字节 | 字段 |
|------|------|
| 0–1 | FIRST ELEMENT ADDRESS REPORTED |
| 2–3 | NUMBER OF ELEMENTS AVAILABLE |
| 4 | 保留 |
| 5–7 | BYTE COUNT OF REPORT AVAILABLE(24 位) |

**页头(8 字节)**:

| 字节 | 字段 |
|------|------|
| 0 | ELEMENT TYPE CODE(1h–4h) |
| 1 | bit 7 = PVOLTAG, bit 6 = AVOLTAG |
| 2–3 | ELEMENT DESCRIPTOR LENGTH(单个描述符长度) |
| 4 | 保留 |
| 5–7 | BYTE COUNT OF DESCRIPTOR DATA(24 位) |

**元素描述符**: 12 字节公共区在前, 其后按页头的 PVOLTAG / AVOLTAG 追加卷标, 数据传输元素在卷标之后再追加 DVCID:

| 偏移(描述符内) | 字段 |
|------|------|
| 0–1 | ELEMENT ADDRESS(元素地址) |
| 2 | bit 0 = FULL(bit 0 = 1 表示有介质) |
| 3 | 保留 |
| 4–5 | ADDITIONAL SENSE CODE / QUALIFIER |
| 6–11 | 元素类型相关(SVALID/INVERT、源槽地址等) |
| 12… | PRIMARY VOLUME TAG(36 字节: 前 32 为条码 ASCII), 仅 PVOLTAG = 1 时存在 |
| … | ALTERNATE VOLUME TAG(36 字节), 仅 AVOLTAG = 1 时存在 |
| … | DVCID 设备标识区, 仅数据传输元素且 CDB 请求 DVCID 时存在 |

**DVCID 设备标识区**:

| 偏移(区内) | 字段 |
|------|------|
| 0 | bits 3–0 = CODE SET(2h = ASCII) |
| 1 | bits 3–0 = IDENTIFIER TYPE |
| 2 | 保留 |
| 3 | IDENTIFIER LENGTH |
| 4… | IDENTIFIER(设备标识 ASCII, 通常为驱动器序列号) |

本库把每个描述符解析为: 类型、地址、FULL、条码(去尾部填充)、设备标识(仅数据传输元素)。卷标位置以"12 字节公共区之后"为基准计算; 描述符或页体被截断时干净停止, 不越界。

### REPORT DENSITY SUPPORT 数据

4 字节头 + 若干密度支持数据块:

| 字节 | 字段 |
|------|------|
| 0–1 | AVAILABLE DENSITY SUPPORT LENGTH(其后内容字节数, 自 byte 2 起计) |
| 2–3 | 保留 |
| 4… | 密度支持数据块(每块 52 字节) |

**密度支持数据块(52 字节)**, 本库只取两项:

| 字节(块内) | 字段 |
|------|------|
| 0 | PRIMARY DENSITY CODE(密度代码) |
| 2 | bit 7 = WRTOK(本驱动器可写该密度), bit 6 = DUP, bit 5 = DEFLT |
| 其余 | 名称、位密度、容量等描述(本库不取) |

本库按 52 字节步进遍历各块, 取 PRIMARY DENSITY CODE 与 WRTOK; 结合 MODE SENSE 读回的当前介质密度码, 命中且 WRTOK = 1 判可写, 命中而 WRTOK = 0 判只读, 未命中判拒绝。

### Tape Capacity 日志页数据

LOG SENSE 页 31h。日志页通用结构: 4 字节页头 + 若干日志参数。

**页头(4 字节)**:

| 字节 | 字段 |
|------|------|
| 0 | bits 5–0 = PAGE CODE(= 31h) |
| 1 | SUBPAGE CODE |
| 2–3 | PAGE LENGTH(其后参数字节数) |

**日志参数(通用)**:

| 字节(参数内) | 字段 |
|------|------|
| 0–1 | PARAMETER CODE(参数号) |
| 2 | 参数控制字节 |
| 3 | PARAMETER LENGTH(其后值字节数) |
| 4… | 参数值 |

Tape Capacity 页的参数(值均为 4 字节大端, 单位 **MiB = 2^20 字节**):

| 参数号 | 含义 |
|-------|------|
| 0001h | 主分区剩余容量 |
| 0002h | 备用分区剩余容量 |
| 0003h | 主分区最大容量 |
| 0004h | 备用分区最大容量 |

本库取 0001h(剩余)与 0003h(最大), 值 × 2^20 得字节数。按 PARAMETER LENGTH 步进遍历参数, 越界安全停止。

> 单位为 MiB(2^20)按 IBM LTO SCSI Reference 与 sg_logs 的口径; 该页各值是近似量, 受硬件压缩与格式开销影响。

### MAM 属性数据

READ ATTRIBUTE(SA = 00h)返回 4 字节头 + 若干属性条目:

**头(4 字节)**:

| 字节 | 字段 |
|------|------|
| 0–3 | AVAILABLE DATA(其后属性数据字节数) |

**属性条目**:

| 字节(条目内) | 字段 |
|------|------|
| 0–1 | ATTRIBUTE IDENTIFIER(属性号) |
| 2 | bit 7 = READ-ONLY, bits 1–0 = FORMAT(0 二进制 / 1 ASCII / 2 文本) |
| 3–4 | ATTRIBUTE LENGTH(值字节数) |
| 5… | ATTRIBUTE VALUE |

本库取的 MAM 属性号: **0400h 介质厂商、0401h 介质序列号、0406h 介质生产日期**(ASCII), **0003h 装载次数**(二进制)。按条目长度遍历: 二进制值按大端整数、ASCII 值去尾部填充。字段偏移以 sg3_utils(遵 T10 SPC)为准。

### SCSI 状态字节(SAM)

| 值 | 状态 | 本库归类 |
|----|------|---------|
| 00h | GOOD | 成功 |
| 02h | CHECK CONDITION | 取 sense 判定 |
| 04h | CONDITION MET | 成功 |
| 08h | BUSY | busy |
| 18h | RESERVATION CONFLICT | reservation_conflict |
| 28h | TASK SET FULL | busy |
| 30h | ACA ACTIVE | busy |
| 40h | TASK ABORTED | aborted |

### Sense 数据

本库同时接受固定格式与描述符格式, 由首字节响应码区分。

**固定格式(70h 当前 / 71h 延迟)**:

| 字节 | 字段 |
|------|------|
| 0 | bit 7 = VALID, bits 6–0 = RESPONSE CODE |
| 1 | 废弃 |
| 2 | bit 7 = FILEMARK, bit 6 = EOM, bit 5 = ILI, bits 3–0 = SENSE KEY |
| 3–6 | INFORMATION(4 字节, 常为传输残差) |
| 7 | ADDITIONAL SENSE LENGTH |
| 8–11 | COMMAND-SPECIFIC INFORMATION |
| 12 | ADDITIONAL SENSE CODE(ASC) |
| 13 | ADDITIONAL SENSE CODE QUALIFIER(ASCQ) |

**描述符格式(72h 当前 / 73h 延迟)**:

| 字节 | 字段 |
|------|------|
| 0 | RESPONSE CODE |
| 1 | bits 3–0 = SENSE KEY |
| 2 | ASC |
| 3 | ASCQ |
| 4–6 | 保留 |
| 7 | ADDITIONAL SENSE LENGTH |
| 8… | sense 数据描述符列表 |

描述符列表中每项为"类型(1 字节)+ 长度(1 字节)+ 内容"。本库消费两类: **流命令描述符(04h)**——内容首字节含 FILEMARK/EOM/ILI 位; **信息描述符(00h)**——含 8 字节大端 INFORMATION 字段(取低 32 位)。

**SENSE KEY(低 4 位)**:

| 值 | KEY | 本库归类 |
|----|-----|---------|
| 0h | NO SENSE | 成功(信息位另行消费) |
| 1h | RECOVERED ERROR | 成功 |
| 2h | NOT READY | not_ready, 或 ASC 3Ah 时 no_medium |
| 3h | MEDIUM ERROR | medium_error |
| 4h | HARDWARE ERROR | hardware_error |
| 5h | ILLEGAL REQUEST | illegal_request |
| 6h | UNIT ATTENTION | unit_attention |
| 7h | DATA PROTECT | write_protected |
| 8h | BLANK CHECK | 成功(EOD, 信息性) |
| Ah | COPY ABORTED | hardware_error |
| Bh | ABORTED COMMAND | aborted |
| Dh | VOLUME OVERFLOW | medium_error |
| Eh | MISCOMPARE | hardware_error |
| Fh | COMPLETED | 成功 |

filemark、EOM、EOD 等信息性 sense 不进错误通道, 而在设备层折叠为读写结果的字段。常用 ASC/ASCQ: 3Ah/00h 介质不存在(→ no_medium)、00h/01h 遇到 filemark、00h/02h 到达 EOM、00h/04h 到达 BOP、00h/05h 数据结尾(EOD)。

## LTO 密度代码参考

MODE SENSE 块描述符 byte 0 回报的密度代码, 与 LTO 代次的对应:

| 密度代码 | 代次 |
|---------|------|
| 40h | LTO-1 |
| 42h | LTO-2 |
| 44h | LTO-3 |
| 46h | LTO-4 |
| 58h | LTO-5 |
| 5Ah | LTO-6 |
| 5Ch | LTO-7 |
| 5Dh | LTO-7 M8(Type M, 在 LTO-8 驱动器上写为 9 TB) |
| 5Eh | LTO-8 |
| 60h | LTO-9 |
| 62h | LTO-10 |

WORM 介质沿用相同密度代码, 由条码或 MAM 属性另行区分, 不体现在密度字段上。

## 参考资料

- T10 SPC-4/5(SCSI Primary Commands): INQUIRY、MODE SENSE/SELECT、PREVENT ALLOW、LOG SENSE、READ ATTRIBUTE(MAM 属性)、sense 数据、状态字节。
- T10 SSC-3/4(SCSI Stream Commands): READ/WRITE(6)、SPACE、LOCATE、READ POSITION、WRITE FILEMARKS、LOAD UNLOAD、REPORT DENSITY SUPPORT、模式块描述符与数据压缩页。
- T10 SMC-3(SCSI Media Changer Commands): READ ELEMENT STATUS、MOVE MEDIUM、INITIALIZE ELEMENT STATUS 及元素描述符/卷标/DVCID。
- T10 SAM-5(SCSI Architecture Model): 状态字节取值。
- IBM System Storage LTO Ultrium Tape Drive SCSI Reference(GA32-0928): LTO 密度代码、LOCATE(16) 字段、DVCID 扩展、MAM 属性号、Tape Capacity 单位等 LTO 特定取值。
- sg3_utils(Doug Gilbert, 遵 T10 的参考实现): READ ATTRIBUTE、LOG SENSE 等命令的 CDB 与响应字段偏移交叉核对。
- T10 草案检索: <https://www.t10.org/>。
