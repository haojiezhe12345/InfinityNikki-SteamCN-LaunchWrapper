# Infinity Nikki Steam CN Launch Wrapper

在《无限暖暖》Steam 国服客户端**登录官服账号**, 并**绕过官方启动器**, 直接启动游戏进程

旨在让 Steam 客户端维护游戏更新, 免去官方启动器更新, 以及实现 Steam 渠道服和官服**共用同一份游戏文件, 节省磁盘空间, 避免双重更新**

**进阶项目: [《无限暖暖》官服/B服/Steam/国际服共用文件](https://github.com/haojiezhe12345/InfinityNikkiRegionSwitcher)**

## 使用方法

- 在 Steam 库中右键游戏, 选择 `管理` -> `浏览本地文件`, 进入 `InfinityNikki` 目录
- 将 `InfinityNikkiSteamCNLaunchWrapper.exe` 放入该目录, **使其与 `InfinityNikki.exe` 处于同一个文件夹下**
- 在 Steam 库中右键游戏, 选择 `属性` -> `启动选项`, 填入
  ```
  "<Steam安装目录或游戏库目录>\steamapps\common\Infinity Nikki\InfinityNikki\InfinityNikkiSteamCNLaunchWrapper.exe" %command%
  ```
  ![](Screenshots/exe_and_steam_launch_options.png)
- 然后启动游戏, 选择想要启动 Steam 服或是官服, 即可自动修补 `InfinityNikki.exe` 并拉起进程
  ![](Screenshots/main.png)

> 您无需备份, 也无需修改任何文件, 本程序不会被游戏自动更新覆盖  
> 不想要时, 只需删除 `InfinityNikkiSteamCNLaunchWrapper.exe`, 并清空启动选项即可恢复原状

## 实现原理

### 启动器绕过

在 https://steamdb.info/app/3164330/config/ 查看可见, 游戏针对 Linux (Steam Deck) 提供了特殊的启动参数, 其并不启动 PC 启动器 `launcher.exe`, 而是启动

```
InfinityNikki\InfinityNikki.exe -SkipLauncherTokenCheck_SD
```

经测试, PC 端使用此参数也可以直接启动游戏客户端, 无需启动器

但是, 在 `-SkipLauncherTokenCheck_SD` 参数下, 部分按钮默认使用手柄控制器样式, 对键鼠操作有不兼容, 但从这个参数可以推测出另外一个启动参数, 即:

```
-SkipLauncherTokenCheck
```

使用此启动参数, 既可以绕过启动器, 也不会带来默认使用手柄布局的问题

### 登录国服账号

`InfinityNikki.exe` 是一个 Bootstrapper, 用于拉起游戏本体 `X6Game-Win64-Shipping.exe`, 其会传递参数

```
-CurrentPackageArea=CNS
```

`CNS` 即 Steam 国服渠道服 (标题界面左上角显示游戏版本为 `CNSteam`), 官服启动下则传递 `CN`

经对比, 官服和 Steam 的 `X6Game\Binaries\Win64` 下所有可执行文件均一致, 包括 `X6Game-Win64-Shipping.exe`, 由此判断客户端本体是通过 `CurrentPackageArea` 参数决定调用 Steam 登录还是显示叠纸账号登录

通过对比官服和 Steam 的 `InfinityNikki.exe`, 发现部分字符串不一样, 其中就包含硬编码的 `-CurrentPackageArea=` 参数, UTF-16 编码, 用十六进制编辑器把 `CNS` 改为 `CN ` (注意是把 `S` 替换为空格, 而不是终止符 `00`) 即可修改向 `X6Game-Win64-Shipping.exe` 传递的参数, 使其工作在官服模式下

此外, `InfinityNikki.exe` 重命名后也仍能工作, 所以我们无需修改原文件, 只用复制一份再进行修改即可

`InfinityNikki.exe` 虽然有数字签名, 但不在反作弊保护进程范围内, 修改后仍能正常工作
