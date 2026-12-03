Switch Frame Tap v0.7.23 简体中文汉化版（Switch 端整合包）
============================================================

一、本压缩包包含文件
- atmosphere/contents/0100000000000C20/ & 0C21/
  原版 v0.7.23 系统后台模块与内存助手（无 UI 文本，保持上游原版二进制）。
- switch/.overlays/switch-frame-tap.ovl
  基于 libultrahand 重新编译的游戏内悬浮插件（带 ULTR 标识）：
  支持在任意主机系统语言下正常加载系统简体中文字库，并支持外置 zh-Hans.json 词条覆盖。
- switch/switch-frame-tap/switch-frame-tap.nro
  重新编译的相册/自制程序菜单（HBMenu）管理端：
  已接入主机系统简体中文字库（PlSharedFontType_ChineseSimplified）与中文换行，并支持读取 zh-Hans.json。
- config/switch-frame-tap/dvr-patches/
  原版禁录游戏声音补丁（默认未启用，可在管理端或悬浮插件中按需开启）。
- config/switch-frame-tap/lang/zh-Hans.json
  外置简体中文语言包（UTF-8 格式）。即使删除该文件，.ovl 与 .nro 也会默认以内置简体中文显示；
  若保留或修改该文件，重新打开插件或管理端即可应用自定义译文。

二、安装方法
1. 将压缩包内的 atmosphere、switch、config 文件夹直接解压合并覆盖到 Switch TF 卡根目录
   （压缩包内不包含 config.ini，升级覆盖不会丢失你原有的串流配置）。
2. 重启 Switch（需 Atmosphère 自制系统；游戏内呼出悬浮插件建议配合 Ultrahand Overlay）。

三、使用与更新提示
- 如希望自定义中文译文，可直接用记事本或 VS Code 编辑 TF 卡中的：
  /config/switch-frame-tap/lang/zh-Hans.json（请务必保存为 UTF-8 无 BOM 编码）。
- 本汉化包默认不覆盖您的个人设置；管理端「更新」页面已指向汉化仓库
  https://github.com/GuoDongG/switch-frame-tap-zh 。
- 本项目基于 TomasUribe/switch-frame-tap (v0.7.23) 与 ppkantorski/libultrahand 开源代码修改编译，
  遵循 GPL-2.0（及 libultra 部分 CC-BY-4.0）开源协议。
  汉化分支：https://github.com/GuoDongG/switch-frame-tap-zh
