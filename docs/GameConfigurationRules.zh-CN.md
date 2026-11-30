# 游戏配置规则库

## NVIDIA App 缓存优先

选择游戏后，后台优先根据 NVIDIA App 本机目录匹配游戏，读取其 OpsState 中 AC/DC 当前配置的 targetSettings。只展示保存的逐项当前值，不采用推荐配置，也不推断低、中、高总档位。NVIDIA App 缓存更新时间显示在配置页；缓存不等于游戏实时生效状态。没有匹配或没有当前值时，自动回退到下述配置文件规则。

显示名称可本地化；原始设置名和值另存于测试快照，以便历史对比和按完整配置分榜。驱动附加设置单独展示。测试开始后冻结快照，缓存后续变化不会改写旧记录。客户端随包附带只读缓存桥及运行库，玩家无需安装 Python、导入 JSON 或设置数据库。缓存格式属于 NVIDIA App 内部实现，升级后可能需要适配；这不是 NVIDIA 官方公开接口。缓存桥构建方法和第三方声明见 tools/NvidiaSettingsBridge/README.md。

本文面向开发维护人员。Frame Lab 通过同一通用引擎读取 UTF-8 INI、JSON 和 KeyValues。内置规则保留 UE、CS2、Apex、Slay the Spire 2；支持的格式内，新增游戏和修正枚举只更新规则。规则自动装载，本地历史自动创建和连接，玩家无需导入文件或填写数据库信息。没有规则的游戏、私有二进制配置或未映射字段仍需适配，不能自动理解所有游戏。后台规则更新已接入分发接口；当前发行配置只连本机开发服务，公网 HTTPS 来源尚未部署。

## 使用和版本

### 后台更新与维护发布

内置规则默认离线使用。维护者如需托管规则目录，可为程序配置 FRAME_LAB_GAME_RULES_SERVICE_URL。客户端读取同一来源的 /api/v1/game-config/rules，支持 ETag，校验成功后原子替换本地规则。

分发服务读取 server/game-rules/catalog.json，当前发布 revision3。维护人员可单独编辑完整集合并递增版本，然后使用开发构建中的 `FrameLabPublishRules.exe 新规则文件 服务器活动catalog路径` 发布。这个维护工具复用客户端完整规则验证及原子提交，不随玩家包提供操作入口。可用服务端环境变量 FRAME_LAB_GAME_RULES_FILE 指向运维发布目录；它不是玩家设置。规则更新独立于客户端重新构建，维护方仍需提供新游戏声明。

本版未配置托管地址。连接失败或收到无效更新时继续使用本地规则。

发布包内置规则通过 Qt 资源自动装载，不依赖用户维护文件。内部维护接口 importGameRules()/importCatalog() 验证后通过 QSaveFile 原子替换用户目录下的 game-rules/catalog.json，并重读当前游戏配置；玩家页面没有此操作入口。此目录由 Qt 的 AppLocalDataLocation 决定；正式 Windows 程序通常位于 %LOCALAPPDATA%/QtRealtimePerformanceMonitor/game-rules。

包内 builtin-reference.json 是维护参考副本，不是运行时覆盖文件。内置 revision 为1，维护更新使用2或更大整数；以后必须高于当前有效 revision。schemaVersion 固定为1。更新文件是“完整的用户覆盖集合”：同 id 替换内置规则，新 id 追加；后续导入需包含此前已导入的全部 id，避免无声丢失已支持游戏。未覆盖的内置规则继续保留。后台更新活动 catalog.json 也会被观察并重读，发布者应遵守版本递增。

无效、过旧或损坏的外部规则自动回退到内置版本；维护导入失败不替换原文件。版本和来源仅保存在内部诊断/历史快照，玩家详情只显示画质。原子替换、游戏配置删除和重新创建均会重读。手动字段优先；已开始测试及历史记录保存自己的冻结快照，历史比较忽略规则元数据。

## 最小新增游戏示例

以下是独立文件，不依赖专用 C++ 分支。localAppData 指当前用户本地数据目录；实际文件为该目录下 ExampleGame/settings.json。

~~~json
{
  "schemaVersion": 1,
  "revision": 2,
  "rules": [{
    "id": "example-game",
    "game": "示例游戏",
    "executables": ["ExampleGame.exe"],
    "priority": 90,
    "parser": {"format": "json"},
    "locations": [{"root": "localAppData", "path": "ExampleGame/settings.json"}],
    "outputs": [
      {"kind": "resolution", "x": "video/width", "y": "video/height", "field": "resolution"},
      {"kind": "enum", "key": "video/quality", "field": "preset", "values": {"2": "高"}},
      {"kind": "integer", "key": "video/detail", "label": "阴影", "min": 0, "max": 4, "values": {"1": "低"}}
    ],
    "notes": ["仅采用已确认字段，未保存的游戏内调整可能不同"]
  }]
}
~~~

## 规则字段

- id：唯一的小写字母、数字、连字符，最长64字符。game：可选显示名。executables：仅按可执行文件名匹配，支持 * 和 ?，忽略大小写。priority：0–100，选最高且唯一匹配；并列不猜测。内置通用 UE 为0，具体游戏宜高于0。names 可设置 executable/name 对用于通用规则的显示名。
- parser.format：json / ini / keyvalues。JSON 对象嵌套用 / 访问，例如 video/width；数组不提取。KeyValues 指定 root（例如 video.cfg），支持嵌套对象，以 / 访问。INI 用 sections 声明别名，例如 {"settings":{"suffix":"GameUserSettings"},"video":{"exact":"Graphics"}}，输出 key 为 video/Width。exact 区分大小写，suffix 忽略大小写。
- locations：固定根目录与相对文件路径。root 可选 localAppData、roaming、home、executableDirectory、unrealProject、steamUser。unrealProject 仅从 Binaries/Win64 标准结构推导。steamUser 优先当前 Steam 账户，无明确账户时仅在唯一配置文件存在时采用。
- path：使用 / 分隔，禁止绝对路径、..、通配符、命令及链接跨根目录。{project} 默认是剥离 -Win64-Shipping / -Win64-Development 后的文件名。通用 unreal 规则在标准 Binaries/Win64 结构下还会尝试实际工程目录名，并在 localAppData 的单层目录中按名称匹配，忽略大小写、空白、横线和下划线；不做相似度或子串猜测。索引最多512个目录，超限保持未确认；观察父目录以检测后续新增。其它规则的占位符含义不变。{user} 是单层账户目录，仅允许独占一个路径段，不递归扫描。多份配置（包含不同别名及安装目录中的配置）保持未确认，不按时间猜。
- outputs：最多60项，只输出 field 或 label 声明的字段。field 仅允许 resolution、preset、rayTracing、rtPreset、upscaling、quality；label 为独立图形选项，最多80字符，不能冒充来源元数据。规则库最多128条、1MiB；游戏配置同为1MiB上限。

## 输出与条件

- resolution：x / y 指向宽高，只接受有效整数和尺寸范围。是否能代表当前输出由规则的 when 约束，不能把全屏窗口化旧窗口尺寸当当前分辨率。
- enum：key 与 values 白名单映射；未知值不填写。lowercase:true 可先将源值转为小写。rayTracing 只接受映射后的 "true" / "false"。
- integer：key、min、max，显式枚举范围内的已确认值使用 values 映射并附配置数字；未映射数字显示“配置值 N（未映射）”，不会猜档位。
- uniform：keys 数组、minimumCount、values、mixed，用于若干同等级的 UE 质量项。缺少足够有效项不填；任一已出现的质量值未映射或重复冲突时也不填，不能误判为自定义。所有已出现的值均已映射且数量足够时，一致使用对应等级，不一致使用 mixed。UE 等级不等同于游戏自定义总预设；CS2/Apex 仍不会凭个别选项猜测整体档位。
- choice：cases 是 when/value 列表，恰好一个条件命中才输出。
- when：{"key":"video/fullscreen","equals":false}，或 {"all":[条件...]} / {"any":[条件...]}，最多4层。JSON 布尔和数字条件保持类型，INI / KeyValues 条件通常使用字符串。条件缺字段或值冲突视为不满足。

重复 JSON 成员、重复 KeyValues 键、截断结构会拒绝；INI 重复设置键使该键失效。读取和展示只采用白名单，不保存账户、令牌或配置正文。不执行脚本、不读取游戏内存、不改写游戏配置。规则来自磁盘的已保存值，不证明游戏当前已应用。

CS2 当前友好枚举只映射已实测档位；其它值显示数字。映射依据见 .codex/reports/2026-10-19-GameConfigurationLiveValidation.md，不用单个档位推测整套枚举。

目录匹配的架构参考：[Game Settings Master 的 matcher.rs](https://github.com/MikeSaito/Game-Settings-Master/blob/main/src-tauri/src/discovery/config_index/matcher.rs)。本项目用既有 Qt 规则引擎独立实现，保留所有候选以检查歧义，不采用首个命中。没有引入第三方程序、运行时依赖或网络查询。


Slay the Spire 2（2026-11-05实测）新增全屏开关、16:9、自适应同步、帧数上限、8× MSAA、窗口缩放及后台限帧细项。映射依据为本机视频菜单与已保存settings.save的对应字段；未实测枚举仍未知。全屏开关不证明独占全屏；旧窗口尺寸不当作全屏输出分辨率。
