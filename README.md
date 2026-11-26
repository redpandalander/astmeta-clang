# astmeta-clang

用 libclang 解析 C 头文件里的结构体，把每个成员的**映射后类型、`offset`、`bit_offset`、位宽、名字**固化成描述文件（bin / JSON），并提供一个零 clang 依赖的读库与反射接口，按偏移/位偏移从业务报文（payload）取数。

能够以一种**不**优雅的方式在运行期将C结构体转换为json对象。

- **分析期**：clang 计算布局，校验类型、对齐、位域与尺寸，不合规即报错；
- **运行期**：`load()` 描述文件 + `Reflector` / `PayloadToJson`，按字段读取 payload；
- **工具**：`astmeta analyse / dump / convert / verify / decode / info`；
- **定位**：不是通用 ORM，只做基于偏移与位域的缓冲区访问。
- **接口文档**：[astmeta-clang API](https://redpandalander.github.io/astmeta-clang/) 

## 构建

要求：CMake ≥ 3.20、C++17 编译器、仓库内 `third_party/libclang`为clang20.1版本的库和头文件（含 `bin/libclang.dll`、`lib/clang/20`、`include/clang-c`）。

```powershell
cmake -G Ninja -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

- 本仓库已在 **MSYS2 MinGW-w64 g++ 16.2 + CMake 4.4 + Ninja** 上验证；MSVC / Clang 的 CMake 分支已提供，但未在当前环境实测。
- 单配置生成器未指定构建类型时默认 `Debug`；性能基准请用 Release：

  ```powershell
  cmake -G Ninja -B build-rel -DCMAKE_BUILD_TYPE=Release
  cmake --build build-rel
  ```

- 构建后 `libclang.dll` 与 `lib/clang/20` 会自动部署到可执行文件目录。


## 快速使用


### 1. 构建

```powershell
cmake -G Ninja -B build
cmake --build build
```

### 2. 分析头文件，生成描述文件

```powershell
.\build\astmeta.exe analyse tests/cases/struct_define.h `
    -I tests/shim --format=bin -o tests/data/struct_define.bin --verbose
```

预期输出（关键行）：

```text
types 3, fields 9
wrote tests/data/struct_define.bin
```

`-I tests/shim` 是编译环境需要的兼容垫片：头文件 `#include <inttypes.h>`，而 clang 自带的 `inttypes.h` 会继续找系统头，如编译环境下没有 MSVC/Windows SDK,需要使用垫片转发 `<stdint.h>`。

### 3. 校验与查看描述文件

```powershell
.\build\astmeta.exe verify tests/data/struct_define.bin
.\build\astmeta.exe dump tests/data/struct_define.bin --stats --compact -o build\sd_dump.json
```

预期：

```text
OK: 3 types, 9 fields
types 3, fields 9, bin 406 B
```

### 4. 把测试报文解码成 JSON

```powershell
.\build\astmeta.exe decode tests/data/struct_define.bin `
    tests/data/struct_define_data.bin `
    --type class_info_t --string person_name -o build\class_info.json
```

输出片段（`students` 为节选）：

```json
{
  "type": "class_info_t",
  "size": 8158,
  "payload_size": 8158,
  "values": {
    "class_number": 20240001,
    "class_teacher": {
      "person_type": 2,
      "person_number": 1001,
      "person_name": "teacher_zhang",
      "sex": 1,
      "age": 45
    },
    "student_count": 3,
    "students": [
      { "person_type": 3, "person_number": 20240001, "person_name": "alice", "sex": 0, "age": 18 },
      { "person_type": 3, "person_number": 20240002, "person_name": "bob", "sex": 1, "age": 19 },
      { "person_type": 3, "person_number": 20240003, "person_name": "carol", "sex": 0, "age": 20 }
    ]
  }
}
```

说明：

- 固定数组按声明维度**全量输出**（`students` 有 30 个元素，其中有效 3 个由 `student_count` 界定；上面只展示前 3 个）。
- `--string person_name` 只把指定成员按 `\0` 截断成字符串；默认 `--numbers` 输出数字数组。
- 类型名省略时，若描述文件里只有一个 struct/union 会自动选择；否则用 `--type`，可先 `--list-types` 查看。

### 5. 重新生成测试报文（可选）

如需要从头文件源码生成测试数据：

```powershell
.\build\struct_define_gen.exe tests/data/struct_define_data.bin
```

预期：`wrote tests/data/struct_define_data.bin (8158 bytes)`。生成器包含同一头文件并用 `static_assert` 校验 263 / 8158 两个尺寸。

### 6. 自动化测试

```powershell
ctest --test-dir build -R e2e_struct_define --output-on-failure
```

对应 `e2e_struct_define_meta`（分析）与 `e2e_struct_define_read`（用反射校验报文）两个用例。全量测试：

```powershell
ctest --test-dir build --output-on-failure
```

## 常用命令

> 下面示例中的 `astmeta` 指构建目录里的可执行文件：PowerShell 用 `.\build\astmeta.exe`，其它 shell 用 `build/astmeta`。各子命令支持 `--help`，例如 `astmeta decode --help`。

```powershell
# 分析头文件 → bin 描述文件（同输入 + 同版本 + 同目标 = 逐字节可复现）
.\build\astmeta.exe analyse protocol.h -o protocol.bin --format=bin

# 其它输出：json / c-header / csv
.\build\astmeta.exe analyse protocol.h --format=json -o protocol.json --pretty
.\build\astmeta.exe analyse protocol.h --format=c-header -o protocol_meta.h
.\build\astmeta.exe analyse protocol.h --format=csv -o protocol.csv

# 读描述文件 / 转换 / 复核
.\build\astmeta.exe dump protocol.bin --verify --stats
.\build\astmeta.exe dump protocol.bin --profile=tree --dump-bits=msb
.\build\astmeta.exe convert protocol.bin protocol.json
.\build\astmeta.exe verify protocol.bin
.\build\astmeta.exe verify protocol.bin --probe

# 业务报文（payload）按结构解码成 JSON
.\build\astmeta.exe decode protocol.bin payload.bin --type my_frame_t -o payload.json
.\build\astmeta.exe decode protocol.bin payload.bin --type my_frame_t --string person_name --compact
.\build\astmeta.exe decode protocol.bin payload.bin --type my_frame_t --strings --compact
.\build\astmeta.exe decode protocol.bin --list-types

.\build\astmeta.exe info
```

常用选项：`-I dir`、`-D name[=v]`、`--std=c11`、`--target=TRIPLE`、`--resource-dir=DIR`、`--anchor=NAME`、`--all`、`--include-filter=GLOB`、`--Werror`、`--with-source`。

## decode 输出说明

- 记录 → JSON 对象；数组 → JSON 数组（多维按维数嵌套）；位域 → 数字；匿名填充位域不输出。
- 浮点按 `double` 输出；`NaN` / `Infinity` / `-Infinity` 输出为字符串。
- 字符串控制：
  - `--string PATH`（可重复）只转换指定成员：裸名（`--string person_name`）匹配任意记录，点分路径（`--string class_teacher.person_name`）精确匹配；数组下标不写进路径，`students.person_name` 匹配所有元素。
  - `--strings` 把**所有**一维单字节数组转成字符串（可能误伤二进制字节数组）；默认 `--numbers`。
  - 字符串按第一个 `\0` 截断，`char[255]` 这类定长缓冲区只输出有效内容；引号、反斜杠与控制字符会被 JSON 转义。
- 报文小于类型所需字节数时报 `payload is too small`，退出码 5。
- 固定数组不会被计数字段裁剪（如 `student_count` 只由 payload 值表达）；需要更短输出时请解码后自行裁剪，或按字段读取。

## 退出码

| 码 | 含义 | 触发示例 |
|---:|---|---|
| 0 | 成功 | 分析 / dump / convert / verify / decode 正常完成 |
| 1 | 命令行参数错误（含不受支持的 `--target`、多类型未指定 `--type`） | `astmeta analyse --bogus` |
| 2 | 输入文件不存在或无权限 | `astmeta verify missing.bin` |
| 3 | 结构体不合规（类型、布局或尺寸校验失败），或 `--Werror` 下的警告 | `bf_half.h`（位域段跨度不是存储单元整数倍） |
| 4 | 输出格式或版本不支持 / 无法识别输入 | `astmeta dump CMakeLists.txt` |
| 5 | 数据损坏（CRC 不符、截断、payload 小于类型尺寸） | `astmeta verify corrupt.bin` |
| 70 | 内部错误 | 预留 |

## 目录结构

```
include/astmeta/        公开头文件（model / format / reflect / payload_json / validate / analyze / formats）
src/core/               Result / Error（错误码 + 说明 + 位置）
src/model/              模型查询、validate（类型/布局/尺寸一致性）、equals、排序
src/format/             bin、JSON、c-header、csv 后端；注册表、探测、字符串池、CRC32
src/reflect/            标量/位流取数、路径反射、payload → JSON
src/analyze/            libclang 分析器（两遍式物化、类型映射、位域采集、pack 扫描、作用域过滤）
tools/astmeta_main.cpp  CLI
examples/               01 纯内存 · 02 往返 · 03 自定义格式 · 04 反查字段 · 05 生成 c-header
tests/                  单测、cases 用例、data 报文、shim 垫片、tools 校验器、bench 基准
docs/                   流程测试说明（struct_define）
docs/api/               接口说明静态网页
third_party/libclang/   随仓库的 libclang（Windows）
```

## 新增一种输出格式

实现 `astmeta::ISerializer`（`name()` / `extension()` / `Write()`），注册一行即可，无需改动 core / analyze / CLI：

```cpp
class TomlWriter final : public astmeta::ISerializer {
 public:
  std::string_view name() const override { return "toml"; }
  std::string_view extension() const override { return ".toml"; }
  astmeta::Status Write(const astmeta::Schema&, astmeta::ByteSink&,
                        const astmeta::FormatOptions&) const override;
};
astmeta::FormatRegistry::Instance().RegisterSerializer(
    std::unique_ptr<astmeta::ISerializer>(new TomlWriter()));
```

完整示例见 [examples/03_custom_format.cpp](examples/03_custom_format.cpp)。读端实现 `IDeserializer` 并用 `RegisterDeserializer` 注册。

## 行为约定

- 成员类型限于定宽整数（`intN_t`/`uintN_t`）、`char`、`float`/`double`、合法记录、定长数组与可解析的 `typedef`；`_Bool`、指针、`union`、匿名成员、柔性数组（`T x[]`）、变长数组一律报错。
- `enum` 可以作为独立类型被描述，但不能作为结构体成员；零长数组（`T x[0]`）视为变长尾部，只允许出现在记录的最后一个成员。
- 只接受 `pack(1)`（记录 `alignof == 1`）；解析前会扫描源码中的 `#pragma pack(2/4/8)`（含 `push` 形式）并直接报错，宏展开生成的不保证检出。
- 位域按 MS 位域布局：同段同基础类型、字段不跨存储单元、段跨度为存储单元整数倍；匿名填充位域进入字段表并标记 `is_padding`。
- 描述文件的固定宽度整数一律**大端**，头部含 magic / 版本 / CRC；业务报文默认**小端**，解析端按字段组装、按位切片，字节序由 `ASTMETA_PAYLOAD_BYTE_ORDER` 编译选项切换（不影响位域取位）。
- 分析目标只接受白名单：`x86_64-pc-windows-msvc`（默认）/ `i686-pc-windows-msvc`，不按宿主推断。

## 测试

`ctest` 共 **28** 个用例，覆盖：模型与校验（类型/布局/尺寸一致性）、bin 逐字节 golden（261 B / CRC `48 55 E8 DD`）、截断与 CRC 篡改、JSON 等价、反射取数、分析器错误矩阵、CLI 退出码矩阵、示例冒烟、端到端用例、1 万成员基准。基准门限只在 Release 构建中生效。

## 常见问题

- **`inttypes.h` 找不到**：分析 `struct_define.h` 时加 `-I tests/shim`（原因见快速使用第 2 步）。
- **如需设置预编译宏**：通过显式传 `-DPRE_COMPILE_PARAM=1`设置PRE_COMPILE_PARAM宏的数值为1；
- **decode 输出很大**：固定数组按声明维度全量展开；
- **`decode` 提示 `schema has multiple struct/union types`**：用 `--list-types` 查看候选并加 `--type`。
