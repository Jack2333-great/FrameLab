# NvApp 只读配置桥

只读解析 NVIDIA App 的 OpsState 缓存，输出目标游戏的逐项当前设置。
通过 ApplicationStorage 的完整 exe 路径对应 LocalId；没有精确匹配时使用唯一最深安装目录，不根据相似游戏名称猜测。
不启动或控制 NVIDIA App，不调用优化接口，不读取游戏内存。
缓存可能过时，主程序展示缓存更新时间；没有缓存时自动退回配置文件解析。

运行 PrepareBuild.ps1 准备项目 build/Tooling/nvidia-cache-venv 构建环境，最终用户无需安装 Python。
运行依赖：dfindexeddb==20260210、python-snappy==0.7.3、zstd==1.5.7.2。
Windows 的 snappy 使用 wheel 版本；dfindexeddb 的旧依赖声明通过 --no-deps 安装后单独核验。
冻结构建使用 PyInstaller==6.16.0；CMake 仅构建已准备依赖，不自动联网安装。

第三方来源及许可：

- Google dfindexeddb：Apache-2.0，https://github.com/google/dfindexeddb
- python-snappy：BSD，https://github.com/andrix/python-snappy
- cramjam：MIT，https://github.com/milesgranger/cramjam
- zstd Python binding：BSD，https://github.com/sergey-dryabzhinsky/python-zstd
- Python：PSF，https://www.python.org/psf/license/
- PyInstaller：GPL 含 bootloader 分发例外，https://pyinstaller.org/en/stable/license.html

依赖的原始许可和包元数据随冻结桥一起打包。此组件是本项目的缓存格式适配，
并非 NVIDIA 官方公开 API；应用升级改变缓存格式时，应保留配置文件回退。
