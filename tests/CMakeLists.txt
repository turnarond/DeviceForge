find_package(Qt6 REQUIRED COMPONENTS Core Network Test Sql SerialBus)
# --- 批量命令共享执行内核（协议默认值、顺序、重试与重启断开终态） ---
add_executable(tst_batch_command_runner
    command/tst_batch_command_runner.cpp
    ${CMAKE_SOURCE_DIR}/src/command/BatchCommandRunner.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/ProtocolRegistry.cpp
)
target_include_directories(tst_batch_command_runner PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_batch_command_runner PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_batch_command_runner COMMAND tst_batch_command_runner)
if(_qt_bin_dir)
    set_tests_properties(tst_batch_command_runner PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()
add_executable(tst_deploy_reboot
    command/tst_deploy_reboot.cpp
)
target_include_directories(tst_deploy_reboot PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_deploy_reboot PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_deploy_reboot COMMAND tst_deploy_reboot)
if(_qt_bin_dir)
    set_tests_properties(tst_deploy_reboot PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- 可靠传输基础类型测试（状态机、退避与错误分类）---
add_executable(tst_transfer_types
    transfer/tst_transfer_types.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/TransferTypes.cpp
)
target_include_directories(tst_transfer_types PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_transfer_types PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_transfer_types COMMAND tst_transfer_types)
if(_qt_bin_dir)
    set_tests_properties(tst_transfer_types PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- FTP/SFTP 可靠传输通道包装契约测试（Mock Adapter，不连接服务器）---
add_executable(tst_transfer_channel
    transfer/tst_transfer_channel.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/AdapterTransferChannel.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/LocalTransferChannel.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/TransferTypes.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/FtpAdapter.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/SshAdapter.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/FtpListParser.cpp
)
target_include_directories(tst_transfer_channel PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_transfer_channel PRIVATE
    Qt6::Core Qt6::Network Qt6::Test
    ${LIBCURL_IMPL_LIB}
    ${LIBSSH2_LIB}
    lwlog
)
add_test(NAME tst_transfer_channel COMMAND tst_transfer_channel)
if(_qt_bin_dir)
    set_tests_properties(tst_transfer_channel PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${_qt_bin_dir};PATH=path_list_prepend:${CMAKE_SOURCE_DIR}/lib")
endif()

# --- 单文件可靠传输执行器（重试、取消、目标变更与原子提交）---
add_executable(tst_transfer_executor
    transfer/tst_transfer_executor.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/LocalTransferChannel.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/TransferExecutor.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/TransferTypes.cpp
)
target_include_directories(tst_transfer_executor PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_transfer_executor PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_transfer_executor COMMAND tst_transfer_executor)
if(_qt_bin_dir)
    set_tests_properties(tst_transfer_executor PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- 按设备串行传输调度器（FIFO、并发、取消、事件节流与生命周期）---
add_executable(tst_transfer_scheduler
    transfer/tst_transfer_scheduler.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/TransferScheduler.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/TransferTypes.cpp
)
target_include_directories(tst_transfer_scheduler PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_transfer_scheduler PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_transfer_scheduler COMMAND tst_transfer_scheduler)
if(_qt_bin_dir)
    set_tests_properties(tst_transfer_scheduler PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

set(NETRELAY_DIR ${CMAKE_SOURCE_DIR}/src/tools/NetRelayTool)

add_executable(tst_nrec
    NetRelayTool/tst_nrec.cpp
    ${NETRELAY_DIR}/RelayRecorder.cpp
    ${NETRELAY_DIR}/RelayRecording.cpp
    ${NETRELAY_DIR}/RelayPlayer.cpp
)
target_include_directories(tst_nrec PRIVATE
    ${NETRELAY_DIR}
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_nrec PRIVATE Qt6::Core Qt6::Network Qt6::Test)
add_test(NAME tst_nrec COMMAND tst_nrec)

# 让 ctest 直接运行时能找到 Qt 运行时 DLL（否则 Windows 报 0xc0000135 DLL_NOT_FOUND）
get_target_property(_qt_core_dll Qt6::Core IMPORTED_LOCATION_RELEASE)
if(NOT _qt_core_dll)
    get_target_property(_qt_core_dll Qt6::Core IMPORTED_LOCATION)
endif()
if(_qt_core_dll)
    get_filename_component(_qt_bin_dir "${_qt_core_dll}" DIRECTORY)
    get_filename_component(_qt_prefix "${_qt_bin_dir}" DIRECTORY)
    set(_qt_plugin_dir "${_qt_prefix}/plugins")
    set_tests_properties(tst_nrec PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- OPC UA 安全纯逻辑测试（配置校验 / 信任库 / TOFU 判定，仅头文件，不触网）---
# 注：注册位置刻意在 _qt_bin_dir 计算之后（同 tst_relay_addr 口径），否则
#     ENVIRONMENT_MODIFICATION 在 configure 期取到空值，ctest 直跑将报 0xc0000135。
add_executable(tst_opcua_security opcua_security/tst_opcua_security.cpp)
target_include_directories(tst_opcua_security PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(tst_opcua_security PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_opcua_security COMMAND tst_opcua_security)
if(_qt_bin_dir)
    set_tests_properties(tst_opcua_security PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- OPC UA 安全环回集成测试（进程内 Basic256Sha256 服务端 + 测试证书工厂）---
# 证书只生成到 QTemporaryDir；OpcUaAdapter.cpp 编入本目标以复用真实的安全装配路径。
add_executable(tst_opcua_secure_loopback
    opcua_security/tst_opcua_secure_loopback.cpp
    opcua_security/TestCertFactory.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/OpcUaAdapter.cpp
)
target_include_directories(tst_opcua_secure_loopback PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_opcua_secure_loopback PRIVATE
    Qt6::Core Qt6::Network Qt6::Test open62541
)
add_test(NAME tst_opcua_secure_loopback COMMAND tst_opcua_secure_loopback)
# 固定端口 48450/48451：声明为独占资源，并行 ctest 时不会有两轮同时占用端口。
# （与 TIMEOUT 先例同理，置于 _qt_bin_dir 守卫之外，保证无条件生效。）
set_tests_properties(tst_opcua_secure_loopback PROPERTIES
    RESOURCE_LOCK opcua_secure_loopback_port)
if(_qt_bin_dir)
    set_tests_properties(tst_opcua_secure_loopback PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- NetRelayTool 组播/转发地址校验单元测试（纯逻辑，仅依赖 NetRelayTypes.h 头）---
add_executable(tst_relay_addr
    NetRelayTool/tst_relay_addr.cpp
)
target_include_directories(tst_relay_addr PRIVATE
    ${NETRELAY_DIR}
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_relay_addr PRIVATE Qt6::Core Qt6::Network Qt6::Test)
add_test(NAME tst_relay_addr COMMAND tst_relay_addr)
if(_qt_bin_dir)
    set_tests_properties(tst_relay_addr PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- DpapiCrypto 单元测试（Windows DPAPI + base64；非 Windows 为 no-op stub）---
add_executable(tst_dpapi_crypto
    config/tst_dpapi_crypto.cpp
    ${CMAKE_SOURCE_DIR}/src/config/DpapiCrypto.cpp
)
target_include_directories(tst_dpapi_crypto PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_dpapi_crypto PRIVATE Qt6::Core Qt6::Test)
if(WIN32)
    target_link_libraries(tst_dpapi_crypto PRIVATE crypt32)
endif()
add_test(NAME tst_dpapi_crypto COMMAND tst_dpapi_crypto)
if(_qt_bin_dir)
    set_tests_properties(tst_dpapi_crypto PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- ConfigStore 单元测试（SQLite + JSON 导入导出）---
add_executable(tst_config_store
    config/tst_config_store.cpp
    ${CMAKE_SOURCE_DIR}/src/config/ConfigStore.cpp
)
target_include_directories(tst_config_store PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_config_store PRIVATE Qt6::Core Qt6::Sql Qt6::Test)
add_test(NAME tst_config_store COMMAND tst_config_store)
if(_qt_bin_dir)
    set_tests_properties(tst_config_store PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${_qt_bin_dir};QT_PLUGIN_PATH=set:${_qt_plugin_dir}")
endif()

# --- OPC UA 编码隔离测试（不连服务器，纯本机验证 open62541 编码路径）---
add_executable(tst_opcua_encode opcua_encode/tst_opcua_encode.c)
target_link_libraries(tst_opcua_encode PRIVATE open62541)
add_test(NAME tst_opcua_encode COMMAND tst_opcua_encode)

# --- OPC UA 环回隔离测试（进程内起服务端，验证客户端类正确性，与远端无关）---
add_executable(tst_opcua_loopback opcua_encode/tst_opcua_loopback.cpp)
target_link_libraries(tst_opcua_loopback PRIVATE open62541)
add_test(NAME tst_opcua_loopback COMMAND tst_opcua_loopback)

# --- 在线更新检查单元测试（版本解析 + 比较 + ReleaseInfo 默认值）---
add_executable(tst_updatechecker tst_updatechecker.cpp)
target_include_directories(tst_updatechecker PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_updatechecker PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_updatechecker COMMAND tst_updatechecker)
if(_qt_bin_dir)
    set_tests_properties(tst_updatechecker PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- SFTP 上传规划纯逻辑测试（不连服务器）---
# 注：planFolderUpload 定义于 SshAdapter.cpp，故测试目标需编译该 TU 并链接
#     libssh2/lwlog/Qt6::Network（SshAdapter.h 引用 QTcpSocket 头），
#     运行时需 libssh2.dll（PATH 前插 ${CMAKE_SOURCE_DIR}/lib）
add_executable(tst_sftp_plan
    sftp/tst_sftp_plan.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/SshAdapter.cpp
)
target_include_directories(tst_sftp_plan PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_sftp_plan PRIVATE
    Qt6::Core Qt6::Network Qt6::Test
    ${LIBSSH2_LIB}
    lwlog
)
add_test(NAME tst_sftp_plan COMMAND tst_sftp_plan)
if(_qt_bin_dir)
    set_tests_properties(tst_sftp_plan PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${_qt_bin_dir};PATH=path_list_prepend:${CMAKE_SOURCE_DIR}/lib")
endif()

# --- 部署循环 mock 测试（不连服务器，验证设备迭代/取消/失败收集）---
# 注：brief 片段只列测试源，实际还需编译 FtpDeployBackend.cpp（startUpload
#     定义）+ DeploymentRunner.cpp（v2.8 Task 4 起 startUpload 经 Runner 调度）
#     + ConfigStore.cpp（并发度读取）+ ProtocolRegistry.cpp（工厂注册/创建）+
#     FtpAdapter.cpp（部署循环 dynamic_cast<FtpAdapter*> 需要其 RTTI/vtable）+
#     FtpListParser.cpp（被 FtpAdapter.cpp 引用），并链接 Qt6::Concurrent
#     （QtConcurrent::run）+ Qt6::Sql（ConfigStore SQLite）+ lwserverbase
#     （ServiceTask 生命周期 + lwlog）+ libcurl（FtpAdapter 依赖）。
# v2.15 波2 任务10：环回集成用例以 LocalTransferChannel（真盘单层 mkdir + 真盘
#     upload/rename）作为注入通道，验证执行器侧父目录确保全链，故编入该 TU。
add_executable(tst_deploy_loop
    deploy/tst_deploy_loop.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/AdapterTransferChannel.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/LocalTransferChannel.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/TransferExecutor.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/TransferTypes.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/SshAdapter.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/FtpDeployTool/FtpDeployBackend.cpp
    ${CMAKE_SOURCE_DIR}/src/command/BatchCommandRunner.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/FtpDeployTool/DeploymentRunner.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/FtpDeployTool/DeployJob.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/FtpListParser.cpp
    ${CMAKE_SOURCE_DIR}/src/config/ConfigStore.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/ProtocolRegistry.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/FtpAdapter.cpp
)
target_include_directories(tst_deploy_loop PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_deploy_loop PRIVATE
    Qt6::Core Qt6::Concurrent Qt6::Sql Qt6::Test
    Qt6::Network ${LIBSSH2_LIB}
    lwserverbase
    ${LIBCURL_IMPL_LIB}
)
add_test(NAME tst_deploy_loop COMMAND tst_deploy_loop)
if(_qt_bin_dir)
    set_tests_properties(tst_deploy_loop PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir};PATH=path_list_prepend:${CMAKE_SOURCE_DIR}/lib")
endif()

# --- v2.14 #49-2 单发配置→模板纯映射（DeployTemplateMap.h 纯头逻辑，直测；不编产品源码）---
add_executable(tst_deploy_template_map
    deploy/tst_deploy_template_map.cpp
)
target_include_directories(tst_deploy_template_map PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(tst_deploy_template_map PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_deploy_template_map COMMAND tst_deploy_template_map)
if(_qt_bin_dir)
    set_tests_properties(tst_deploy_template_map PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- v2.15 波2 任务7 目录展开纯头（FolderExpand.h 纯逻辑，注入 scanner 脱盘直测；不编产品源码）---
add_executable(tst_folder_expand
    deploy/tst_folder_expand.cpp
)
target_include_directories(tst_folder_expand PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(tst_folder_expand PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_folder_expand COMMAND tst_folder_expand)
if(_qt_bin_dir)
    set_tests_properties(tst_folder_expand PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- v2.15 波2 任务9 评审修复 部署入口装配纯头（DeployEntryBuilder.h 直测；不编产品源码）---
# 覆盖：混合选择扁平+镜像条目、超上限逐字拒绝（I-1 闭环）、全空目录拒绝、
# 无目录 v2.14 扁平口径、快照过期按点击时刻实况重分类（评审 I-2 可测缝）
add_executable(tst_deploy_entry_builder
    deploy/tst_deploy_entry_builder.cpp
)
target_include_directories(tst_deploy_entry_builder PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(tst_deploy_entry_builder PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_deploy_entry_builder COMMAND tst_deploy_entry_builder)
if(_qt_bin_dir)
    set_tests_properties(tst_deploy_entry_builder PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- RemoteFileModel 排序语义测试（纯 model，无网络）---
add_executable(tst_remote_model remote_model/tst_remote_model.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/RemoteFileModel.cpp
)
target_include_directories(tst_remote_model PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_remote_model PRIVATE Qt6::Core Qt6::Gui Qt6::Test)
add_test(NAME tst_remote_model COMMAND tst_remote_model)
if(_qt_bin_dir)
    set_tests_properties(tst_remote_model PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- 主题工具测试（QSS 资源与路径映射）---
add_executable(tst_theme theme/tst_theme.cpp
    ${CMAKE_SOURCE_DIR}/src/app/DeviceForge.qrc
)
target_include_directories(tst_theme PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_theme PRIVATE Qt6::Core Qt6::Gui Qt6::Test)
add_test(NAME tst_theme COMMAND tst_theme)
if(_qt_bin_dir)
    set_tests_properties(tst_theme PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- 双主题色值单源 ThemeTokens.h（Instrument 视觉语言，纯头）---
add_executable(tst_theme_tokens theme/tst_theme_tokens.cpp
)
target_include_directories(tst_theme_tokens PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_theme_tokens PRIVATE Qt6::Core Qt6::Gui Qt6::Test)
add_test(NAME tst_theme_tokens COMMAND tst_theme_tokens)
if(_qt_bin_dir)
    set_tests_properties(tst_theme_tokens PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${_qt_bin_dir};QT_PLUGIN_PATH=set:${_qt_plugin_dir}")
endif()

# --- 双主题像素验证（#18：离屏渲染采样 + 色值字符串断言保底）---
# 渲染依赖 QPA 平台插件（QApplication），故同样前插 Qt bin 并显式指定插件路径
add_executable(tst_qss_pixels theme/tst_qss_pixels.cpp
    ${CMAKE_SOURCE_DIR}/src/app/DeviceForge.qrc
)
target_include_directories(tst_qss_pixels PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_qss_pixels PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
add_test(NAME tst_qss_pixels COMMAND tst_qss_pixels)
if(_qt_bin_dir)
    set_tests_properties(tst_qss_pixels PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${_qt_bin_dir};QT_PLUGIN_PATH=set:${_qt_plugin_dir}")
endif()

# --- 文件源抽象测试（LocalFileSource 纯本地操作） ---
# 注：RemoteFileSource 依赖适配器/协议注册，测试仅在 Task 4 集成后手动验证
add_executable(tst_file_source file_source/tst_file_source.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/LocalFileSource.cpp
)
target_include_directories(tst_file_source PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_file_source PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_file_source COMMAND tst_file_source)
if(_qt_bin_dir)
    set_tests_properties(tst_file_source PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- 面板异步加载测试（代际令牌竞态/重连重试；mock 源注入 FileBrowserPanel）---
# 注：与 brief 片段差异——测试仅引用 FileBrowserPanel/RemoteFileModel/LocalFileSource，
#     RemoteFileSource/FtpAdapter/SshAdapter/ProtocolRegistry 不被 mock 测试触及，
#     故不编译（避免引入 libcurl/libssh2/lwlog/Qt6::Network 链接依赖）
add_executable(tst_panel_async
    panel_async/tst_panel_async.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/FileBrowserPanel.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/FileSearch.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/FileSearchEngine.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/FileSearchDialog.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/LocalFileSource.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/DirCompare.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/FileEncoding.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/FileEditorDialog.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/RemoteFileModel.cpp
    ${CMAKE_SOURCE_DIR}/src/config/ConfigStore.cpp
    ${CMAKE_SOURCE_DIR}/src/config/DpapiCrypto.cpp
)
target_include_directories(tst_panel_async PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_panel_async PRIVATE
    # FileBrowserPanel 的路径历史走 ConfigStore（SQLite）→ 需 Qt6::Sql
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Concurrent Qt6::Sql Qt6::Test
)
if(WIN32)
    target_link_libraries(tst_panel_async PRIVATE crypt32)
endif()
add_test(NAME tst_panel_async COMMAND tst_panel_async)
if(_qt_bin_dir)
    set_tests_properties(tst_panel_async PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- Modbus 寄存器类型映射 + 数量上限纯逻辑测试（不连设备）---
# 注：仅引用 ModbusBackend.h 内的 inline 纯函数，不编译 ModbusBackend.cpp；
#     但头文件依赖 ToolBackend.h（lwserverbase）与 QModbusTcpClient（SerialBus），
#     故链接 lwserverbase（静态库，无符号被引用则不会拉入对象）+ Qt6::SerialBus
add_executable(tst_modbus_mapping modbus/tst_modbus_mapping.cpp)
target_include_directories(tst_modbus_mapping PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_modbus_mapping PRIVATE
    Qt6::Core Qt6::SerialBus Qt6::Test
    lwserverbase
)
add_test(NAME tst_modbus_mapping COMMAND tst_modbus_mapping)
if(_qt_bin_dir)
    set_tests_properties(tst_modbus_mapping PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- Telnet 超时/免认证逻辑测试（本地 QTcpServer，不连外部设备）---
# 注：编译 TelnetAdapter.cpp（Pimpl 实现），链接 lwcommunicate（LWTcpClient，
#     INTERFACE 拉入 lwcomm/lwlog/lwevent）+ lwlog；TcpServer 握手由内核完成，
#     无需事件循环，接受连接但不回包即可驱动"响应超时"路径
add_executable(tst_telnet_timeout
    telnet/tst_telnet_timeout.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/TelnetAdapter.cpp
)
target_include_directories(tst_telnet_timeout PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_telnet_timeout PRIVATE
    Qt6::Core Qt6::Network Qt6::Test
    lwcommunicate lwlog
)
add_test(NAME tst_telnet_timeout COMMAND tst_telnet_timeout)
# TIMEOUT 60 有界化挂起形态（D）：全套并发下偶发无限挂起→单目标 60s 有界失败。
# 置于 _qt_bin_dir 守卫之外，保证 TIMEOUT 无条件生效。
set_tests_properties(tst_telnet_timeout PROPERTIES TIMEOUT 60)
if(_qt_bin_dir)
    set_tests_properties(tst_telnet_timeout PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- 批量命令结果表头回归（v2.11.1：ResizeToContents 使列宽不可拖动）---
# 纯头文件逻辑 BatchResultTable.h（参照 NetRelayTypes.h 模式），QtTest 壳直测
add_executable(tst_batch_result_header
    telnet/tst_batch_result_header.cpp
)
target_include_directories(tst_batch_result_header PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_batch_result_header PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test
)
add_test(NAME tst_batch_result_header COMMAND tst_batch_result_header)
if(_qt_bin_dir)
    set_tests_properties(tst_batch_result_header PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- WebSocket 帧协议纯逻辑（v2.12 页面重构：WsEventTypes.h 直测）---
add_executable(tst_ws_event_types
    WebSocketTool/tst_ws_event_types.cpp
)
target_include_directories(tst_ws_event_types PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_ws_event_types PRIVATE
    Qt6::Core Qt6::Test
)
add_test(NAME tst_ws_event_types COMMAND tst_ws_event_types)
if(_qt_bin_dir)
    set_tests_properties(tst_ws_event_types PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- WebSocket 页面布局回归（v2.12 重构：双栏/列宽/上限/掩码/模式切换）---
# 编入产品源码 WebSocketWidget/WebSocketBackend（widget 构造引用 ConfigStore 启动路径符号）
add_executable(tst_ws_page_layout
    WebSocketTool/tst_ws_page_layout.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/WebSocketTool/WebSocketWidget.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/WebSocketTool/WebSocketBackend.cpp
    ${CMAKE_SOURCE_DIR}/src/framework/ToolWidget.cpp
    ${CMAKE_SOURCE_DIR}/src/config/ConfigStore.cpp
)
target_include_directories(tst_ws_page_layout PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_ws_page_layout PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::WebSockets Qt6::Sql Qt6::Test
    lwserverbase
)
add_test(NAME tst_ws_page_layout COMMAND tst_ws_page_layout)
if(_qt_bin_dir)
    set_tests_properties(tst_ws_page_layout PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${_qt_bin_dir};QT_PLUGIN_PATH=set:${_qt_plugin_dir}")
endif()

# --- WebSocket 本机环回集成（真 Server↔Client，自动端口，不出本机）---
add_executable(tst_ws_loopback
    WebSocketTool/tst_ws_loopback.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/WebSocketTool/WebSocketBackend.cpp
    ${CMAKE_SOURCE_DIR}/src/config/ConfigStore.cpp
)
target_include_directories(tst_ws_loopback PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_ws_loopback PRIVATE
    Qt6::Core Qt6::Network Qt6::WebSockets Qt6::Sql Qt6::Test
    lwserverbase
)
add_test(NAME tst_ws_loopback COMMAND tst_ws_loopback)
if(_qt_bin_dir)
    set_tests_properties(tst_ws_loopback PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${_qt_bin_dir};QT_PLUGIN_PATH=set:${_qt_plugin_dir}")
endif()

# --- 综合日志面板状态纯逻辑回归（v2.11.1 折叠面板 + 初始比例记忆）---
add_executable(tst_log_panel_state
    app/tst_log_panel_state.cpp
)
target_include_directories(tst_log_panel_state PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_log_panel_state PRIVATE
    Qt6::Core Qt6::Test
)
add_test(NAME tst_log_panel_state COMMAND tst_log_panel_state)
if(_qt_bin_dir)
    set_tests_properties(tst_log_panel_state PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

add_executable(tst_window_placement
    app/tst_window_placement.cpp
)
target_include_directories(tst_window_placement PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_window_placement PRIVATE
    Qt6::Core Qt6::Test
)
add_test(NAME tst_window_placement COMMAND tst_window_placement)
if(_qt_bin_dir)
    set_tests_properties(tst_window_placement PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- Updater 文件操作原语测试（issue #22：备份守卫的前提语义 = copyDirectory 失败必须返回 false）---
# 编入产品源码 UpdaterFileOps.cpp（纯 Win32 API，无 Qt 依赖；QtTest 仅作测试壳）
add_executable(tst_updater_fileops
    updater/tst_updater_fileops.cpp
    ${CMAKE_SOURCE_DIR}/src/updater/UpdaterFileOps.cpp
)
target_include_directories(tst_updater_fileops PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_updater_fileops PRIVATE
    Qt6::Core Qt6::Test
)
add_test(NAME tst_updater_fileops COMMAND tst_updater_fileops)
if(_qt_bin_dir)
    set_tests_properties(tst_updater_fileops PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- FtpListParser LIST 解析格式矩阵测试（issue #21：最易碎纯逻辑部件的回归防线）---
# 编入产品源码 FtpListParser.cpp（仅依赖 header-only 的 common/FtpFileInfo.h，无网络）
add_executable(tst_ftplist_parser
    ftplist/tst_ftplist_parser.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/FtpListParser.cpp
)
target_include_directories(tst_ftplist_parser PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_ftplist_parser PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_ftplist_parser COMMAND tst_ftplist_parser)
if(_qt_bin_dir)
    set_tests_properties(tst_ftplist_parser PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- 目录对比纯逻辑测试（v2.12 文件管理增强：元数据口径分类/对齐/收缩）---
add_executable(tst_dir_compare
    dir_compare/tst_dir_compare.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/DirCompare.cpp
)
target_include_directories(tst_dir_compare PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_dir_compare PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_dir_compare COMMAND tst_dir_compare)
if(_qt_bin_dir)
    set_tests_properties(tst_dir_compare PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- 编码探测/转换与冲突谓词纯逻辑测试（v2.12 F4 预览编辑器，Win32 CP 解码）---
add_executable(tst_file_encoding
    file_encoding/tst_file_encoding.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/FileEncoding.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/DirCompare.cpp
)
target_include_directories(tst_file_encoding PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_file_encoding PRIVATE Qt6::Core Qt6::Gui Qt6::Test)
add_test(NAME tst_file_encoding COMMAND tst_file_encoding)
if(_qt_bin_dir)
    set_tests_properties(tst_file_encoding PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- 部署报告数据结构与 CSV/HTML 渲染纯函数测试（v2.8 并行批量部署 Task 1）---
# 编入产品源码 DeployReport.cpp（仅标准库，无 Qt/网络依赖；QtTest 仅作测试壳）
add_executable(tst_deploy_report
    deploy/tst_deploy_report.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/FtpDeployTool/DeployReport.cpp
)
target_include_directories(tst_deploy_report PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/tools/FtpDeployTool
)
target_link_libraries(tst_deploy_report PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_deploy_report COMMAND tst_deploy_report)
if(_qt_bin_dir)
    set_tests_properties(tst_deploy_report PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- DeploymentRunner 并发调度测试（v2.8 并行批量部署 Task 3，零网络）---
# 编入产品源码 DeploymentRunner.cpp + DeployJob.cpp（run() 实际执行路径）+
#     ProtocolRegistry.cpp（mock 工厂注册/创建）。DeployJob 的 useFtps 分支引用
#     FtpAdapter::setUseFtps 符号，故须编入 FtpAdapter.cpp+FtpListParser.cpp 并链接
#     libcurl 导入库（仅满足链接，测试走 mock 适配器不触网）
add_executable(tst_deploy_runner
    deploy/tst_deploy_runner.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/AdapterTransferChannel.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/TransferExecutor.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/TransferTypes.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/SshAdapter.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/FtpDeployTool/DeployReport.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/FtpDeployTool/DeploymentRunner.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/FtpDeployTool/DeployJob.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/FtpListParser.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/ProtocolRegistry.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/FtpAdapter.cpp
)
target_include_directories(tst_deploy_runner PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/include
)
target_link_libraries(tst_deploy_runner PRIVATE
    Qt6::Core Qt6::Test
    ${LIBCURL_IMPL_LIB}
    ${LIBSSH2_LIB} lwlog Qt6::Network
)
add_test(NAME tst_deploy_runner COMMAND tst_deploy_runner)
if(_qt_bin_dir)
    set_tests_properties(tst_deploy_runner PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir};PATH=path_list_prepend:${CMAKE_SOURCE_DIR}/lib")
endif()

add_executable(tst_reboot_preferences command/tst_reboot_preferences.cpp)
target_include_directories(tst_reboot_preferences PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(tst_reboot_preferences PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_reboot_preferences COMMAND tst_reboot_preferences)
if(_qt_bin_dir)
    set_tests_properties(tst_reboot_preferences PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- DeviceRegistry 内存语义测试（v2.11 Task 1；Task 2 起需链 ConfigStore/Codec）---
add_executable(tst_device_registry
    device/tst_device_registry.cpp
    ${CMAKE_SOURCE_DIR}/src/device/DeviceRegistry.cpp
    ${CMAKE_SOURCE_DIR}/src/device/DeviceProfileCodec.cpp
    ${CMAKE_SOURCE_DIR}/src/config/ConfigStore.cpp
)
target_include_directories(tst_device_registry PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(tst_device_registry PRIVATE Qt6::Core Qt6::Sql Qt6::Test)
add_test(NAME tst_device_registry COMMAND tst_device_registry)
if(_qt_bin_dir)
    set_tests_properties(tst_device_registry PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${_qt_bin_dir};QT_PLUGIN_PATH=set:${_qt_plugin_dir}")
endif()

# --- DeviceRegistry ConfigStore 持久化与兼容迁移测试（v2.11 Task 2）---
add_executable(tst_device_registry_store
    device/tst_device_registry_store.cpp
    ${CMAKE_SOURCE_DIR}/src/device/DeviceRegistry.cpp
    ${CMAKE_SOURCE_DIR}/src/device/DeviceProfileCodec.cpp
    ${CMAKE_SOURCE_DIR}/src/config/ConfigStore.cpp
)
target_include_directories(tst_device_registry_store PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(tst_device_registry_store PRIVATE Qt6::Core Qt6::Sql Qt6::Test)
add_test(NAME tst_device_registry_store COMMAND tst_device_registry_store)
if(_qt_bin_dir)
    set_tests_properties(tst_device_registry_store PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${_qt_bin_dir};QT_PLUGIN_PATH=set:${_qt_plugin_dir}")
endif()

# --- v2.16-B 设备栏分组与打开路由纯头测试（无 Store/无 QWidget）---
add_executable(tst_device_bus_groups
    device/tst_device_bus_groups.cpp
)
target_include_directories(tst_device_bus_groups PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(tst_device_bus_groups PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_device_bus_groups COMMAND tst_device_bus_groups)
if(_qt_bin_dir)
    set_tests_properties(tst_device_bus_groups PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${_qt_bin_dir};QT_PLUGIN_PATH=set:${_qt_plugin_dir}")
endif()

# --- TaskTemplateStore 模板数据模型与持久化测试（v2.11 Task 3）---
add_executable(tst_task_template_store
    task/tst_task_template_store.cpp
    ${CMAKE_SOURCE_DIR}/src/task/TaskTemplateStore.cpp
    ${CMAKE_SOURCE_DIR}/src/task/TaskTemplateCodec.cpp
    ${CMAKE_SOURCE_DIR}/src/config/ConfigStore.cpp
)
target_include_directories(tst_task_template_store PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(tst_task_template_store PRIVATE Qt6::Core Qt6::Sql Qt6::Test)
add_test(NAME tst_task_template_store COMMAND tst_task_template_store)
if(_qt_bin_dir)
    set_tests_properties(tst_task_template_store PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${_qt_bin_dir};QT_PLUGIN_PATH=set:${_qt_plugin_dir}")
endif()

# --- TaskTemplateCodec 行编解码往返守卫测试（v2.13 Task 1：外提重构，行为不变）---
add_executable(tst_task_template_codec
    task/tst_task_template_codec.cpp
    ${CMAKE_SOURCE_DIR}/src/task/TaskTemplateCodec.cpp
)
target_include_directories(tst_task_template_codec PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(tst_task_template_codec PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_task_template_codec COMMAND tst_task_template_codec)
if(_qt_bin_dir)
    set_tests_properties(tst_task_template_codec PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${_qt_bin_dir};QT_PLUGIN_PATH=set:${_qt_plugin_dir}")
endif()

# --- 步骤参数校验共享纯函数守卫测试（v2.14 #49-3：引擎/编辑器文案单源）---
add_executable(tst_task_step_validation
    task/tst_task_step_validation.cpp
)
target_include_directories(tst_task_step_validation PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(tst_task_step_validation PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tst_task_step_validation COMMAND tst_task_step_validation)
if(_qt_bin_dir)
    set_tests_properties(tst_task_step_validation PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- TaskExecutionEngine 状态机与阶段恢复测试（v2.11 Task 4，Fake 适配器无网络）---
# 注：引擎日志路径复用 TaskRunStore 的 sanitizeTaskErrorText（终审 Important 2），
#     须一并编入 TaskRunStore.cpp + ConfigStore.cpp（脱敏实现所在 TU）。
add_executable(tst_task_execution_engine
    task/tst_task_execution_engine.cpp
    ${CMAKE_SOURCE_DIR}/src/task/TaskExecutionEngine.cpp
    ${CMAKE_SOURCE_DIR}/src/task/TaskRunStore.cpp
    ${CMAKE_SOURCE_DIR}/src/config/ConfigStore.cpp
    ${CMAKE_SOURCE_DIR}/src/command/BatchCommandRunner.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/ProtocolRegistry.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/FtpAdapter.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/SshAdapter.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/FtpListParser.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/TransferScheduler.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/TransferExecutor.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/TransferTypes.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/AdapterTransferChannel.cpp
)
target_include_directories(tst_task_execution_engine PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(tst_task_execution_engine PRIVATE
    Qt6::Core Qt6::Network Qt6::Sql Qt6::Test
    ${LIBCURL_IMPL_LIB}
    ${LIBSSH2_LIB}
    lwlog
)
add_test(NAME tst_task_execution_engine COMMAND tst_task_execution_engine)
if(_qt_bin_dir)
    set_tests_properties(tst_task_execution_engine PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${_qt_bin_dir};PATH=path_list_prepend:${CMAKE_SOURCE_DIR}/lib")
endif()

# --- TaskRunStore 执行记录/历史筛选/报告数据测试（v2.11 Task 5）---
# 编入产品源码 TaskRunStore.cpp + ConfigStore.cpp（SQLite 持久化）+
#     DeployReport.cpp（任务报告行渲染，验证附加 API 与既有报告同源共存）
add_executable(tst_task_run_store
    task/tst_task_run_store.cpp
    ${CMAKE_SOURCE_DIR}/src/task/TaskRunStore.cpp
    ${CMAKE_SOURCE_DIR}/src/config/ConfigStore.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/FtpDeployTool/DeployReport.cpp
)
target_include_directories(tst_task_run_store PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(tst_task_run_store PRIVATE Qt6::Core Qt6::Sql Qt6::Test)
add_test(NAME tst_task_run_store COMMAND tst_task_run_store)
if(_qt_bin_dir)
    set_tests_properties(tst_task_run_store PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${_qt_bin_dir};QT_PLUGIN_PATH=set:${_qt_plugin_dir}")
endif()

# --- 设备任务中心 UI 测试（v2.11 Task 6：设备档案胶囊/编辑对话框 + 三栏任务中心）---
# 注：任务中心走真实 TaskExecutionEngine，但用例只触发 Validating 校验失败路径
#     （设备缺 Telnet/SSH 端点），全程不建连接、不调适配器工厂；为使引擎可链接
#     仍须编入其依赖 TU（对齐 tst_task_execution_engine 源集合）+ UI 侧
#     DeviceBusWidget/TaskTemplateStore/TaskRunStore/DeviceRegistry/ConfigStore/DpapiCrypto/
#     MultiProgressWidget/DeployReport。Widgets 测试经 QPA 插件（QT_PLUGIN_PATH）。
add_executable(tst_task_center_widget
    ui/tst_task_center_widget.cpp
    ${CMAKE_SOURCE_DIR}/src/task/TaskCenterWidget.cpp
    ${CMAKE_SOURCE_DIR}/src/task/TaskTemplateEditorDialog.cpp
    ${CMAKE_SOURCE_DIR}/src/task/TaskExecutionEngine.cpp
    ${CMAKE_SOURCE_DIR}/src/task/TaskTemplateStore.cpp
    ${CMAKE_SOURCE_DIR}/src/task/TaskTemplateCodec.cpp
    ${CMAKE_SOURCE_DIR}/src/task/TaskRunStore.cpp
    ${CMAKE_SOURCE_DIR}/src/command/BatchCommandRunner.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/ProtocolRegistry.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/FtpAdapter.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/SshAdapter.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/FtpListParser.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/TransferScheduler.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/TransferExecutor.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/TransferTypes.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/AdapterTransferChannel.cpp
    ${CMAKE_SOURCE_DIR}/src/device/DeviceRegistry.cpp
    ${CMAKE_SOURCE_DIR}/src/device/DeviceProfileCodec.cpp
    ${CMAKE_SOURCE_DIR}/src/config/ConfigStore.cpp
    ${CMAKE_SOURCE_DIR}/src/config/DpapiCrypto.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/FtpDeployTool/DeployReport.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/FtpDeployTool/MultiProgressWidget.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/DeviceBusWidget.cpp
)
target_include_directories(tst_task_center_widget PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/include
)
target_link_libraries(tst_task_center_widget PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Sql Qt6::Network Qt6::Test
    ${LIBCURL_IMPL_LIB}
    ${LIBSSH2_LIB}
    lwlog
)
if(WIN32)
    target_link_libraries(tst_task_center_widget PRIVATE crypt32)
endif()
add_test(NAME tst_task_center_widget COMMAND tst_task_center_widget)
if(_qt_bin_dir)
    set_tests_properties(tst_task_center_widget PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${_qt_bin_dir};PATH=path_list_prepend:${CMAKE_SOURCE_DIR}/lib;QT_PLUGIN_PATH=set:${_qt_plugin_dir}")
endif()

# --- 设备任务中心端到端集成测试（v2.11 Task 7：档案圈选→部署→命令→重启→恢复→
#     持久化记录→阶段恢复，无头复刻 TaskCenterWidget 存储写入契约，Fake 适配器零网络）---
# 源集合 = tst_task_execution_engine（引擎可链接闭包）+ TaskTemplateStore/TaskRunStore/
#     DeviceRegistry/DeviceProfileCodec/ConfigStore（生产持久化缝）；无 Widgets/QPA。
add_executable(tst_task_center_e2e
    task/tst_task_center_e2e.cpp
    ${CMAKE_SOURCE_DIR}/src/task/TaskExecutionEngine.cpp
    ${CMAKE_SOURCE_DIR}/src/task/TaskTemplateStore.cpp
    ${CMAKE_SOURCE_DIR}/src/task/TaskTemplateCodec.cpp
    ${CMAKE_SOURCE_DIR}/src/task/TaskRunStore.cpp
    ${CMAKE_SOURCE_DIR}/src/command/BatchCommandRunner.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/ProtocolRegistry.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/FtpAdapter.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/SshAdapter.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/FtpListParser.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/TransferScheduler.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/TransferExecutor.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/TransferTypes.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/AdapterTransferChannel.cpp
    ${CMAKE_SOURCE_DIR}/src/device/DeviceRegistry.cpp
    ${CMAKE_SOURCE_DIR}/src/device/DeviceProfileCodec.cpp
    ${CMAKE_SOURCE_DIR}/src/config/ConfigStore.cpp
)
target_include_directories(tst_task_center_e2e PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(tst_task_center_e2e PRIVATE
    Qt6::Core Qt6::Sql Qt6::Network Qt6::Test
    ${LIBCURL_IMPL_LIB}
    ${LIBSSH2_LIB}
    lwlog
)
add_test(NAME tst_task_center_e2e COMMAND tst_task_center_e2e)
if(_qt_bin_dir)
    set_tests_properties(tst_task_center_e2e PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${_qt_bin_dir};PATH=path_list_prepend:${CMAKE_SOURCE_DIR}/lib;QT_PLUGIN_PATH=set:${_qt_plugin_dir}")
endif()

# --- v2.15 波3 任务13（方案 C）部署页工具栏两行化布局回归 ---
# 仿 tst_task_center_widget + tst_ws_page_layout（Widget 组装层直测）：构造 FtpDeployWidget
# 断言 deployToolbar 容器 = QVBoxLayout + 两个 QHBoxLayout 行（连接/主操作 = 行1，
# 选项/结果 = 行2）。源集合 = FtpDeployWidget 的完整可链接闭包：widget + backend/runner/job +
# 双栏面板族（FileBrowserPanel/Local|RemoteFileSource/DirCompare/FileEncoding/FileEditorDialog/
# RemoteFileModel）+ MultiProgressWidget/DeviceBusWidget + task 编辑器闭包 + transfer + adapter +
# config + device + ToolWidget 基类。构造仅走 setupUi（不建后端/不触网：connectBackendSignals
# 见 m_backend==nullptr 直接返回）。
add_executable(tst_deploy_toolbar_layout
    deploy/tst_deploy_toolbar_layout.cpp
    ${CMAKE_SOURCE_DIR}/src/app/DeviceForge.qrc
    ${CMAKE_SOURCE_DIR}/src/tools/FtpDeployTool/FtpDeployWidget.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/FtpDeployTool/FtpDeployBackend.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/FtpDeployTool/DeploymentRunner.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/FtpDeployTool/DeployJob.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/FtpDeployTool/DeployReport.cpp
    ${CMAKE_SOURCE_DIR}/src/deploy/DeployPreview.cpp
    ${CMAKE_SOURCE_DIR}/src/deploy/DeployPreviewRunner.cpp
    ${CMAKE_SOURCE_DIR}/src/deploy/DeployPreviewDialog.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/RemoteFileModel.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/FtpDeployTool/MultiProgressWidget.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/FtpListParser.cpp
    ${CMAKE_SOURCE_DIR}/src/framework/ToolWidget.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/FileBrowserPanel.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/FileSearch.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/FileSearchEngine.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/FileSearchDialog.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/LocalFileSource.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/RemoteFileSource.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/DirCompare.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/FileEncoding.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/FileEditorDialog.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/DeviceBusWidget.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/FtpAdapter.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/SshAdapter.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/ProtocolRegistry.cpp
    ${CMAKE_SOURCE_DIR}/src/command/BatchCommandRunner.cpp
    ${CMAKE_SOURCE_DIR}/src/config/ConfigStore.cpp
    ${CMAKE_SOURCE_DIR}/src/config/DpapiCrypto.cpp
    ${CMAKE_SOURCE_DIR}/src/device/DeviceRegistry.cpp
    ${CMAKE_SOURCE_DIR}/src/device/DeviceProfileCodec.cpp
    ${CMAKE_SOURCE_DIR}/src/task/TaskTemplateEditorDialog.cpp
    ${CMAKE_SOURCE_DIR}/src/task/TaskTemplateStore.cpp
    ${CMAKE_SOURCE_DIR}/src/task/TaskTemplateCodec.cpp
    ${CMAKE_SOURCE_DIR}/src/task/TaskRunStore.cpp
    ${CMAKE_SOURCE_DIR}/src/task/TaskExecutionEngine.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/AdapterTransferChannel.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/LocalTransferChannel.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/TransferExecutor.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/TransferScheduler.cpp
    ${CMAKE_SOURCE_DIR}/src/transfer/TransferTypes.cpp
)
target_include_directories(tst_deploy_toolbar_layout PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/tools/FtpDeployTool
    ${CMAKE_SOURCE_DIR}/include
)
target_link_libraries(tst_deploy_toolbar_layout PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Concurrent Qt6::Sql Qt6::Test
    ${LIBCURL_IMPL_LIB}
    ${LIBSSH2_LIB}
    lwlog
    lwserverbase
)
if(WIN32)
    target_link_libraries(tst_deploy_toolbar_layout PRIVATE crypt32)
endif()
add_test(NAME tst_deploy_toolbar_layout COMMAND tst_deploy_toolbar_layout)
if(_qt_bin_dir)
    set_tests_properties(tst_deploy_toolbar_layout PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${_qt_bin_dir};PATH=path_list_prepend:${CMAKE_SOURCE_DIR}/lib;QT_PLUGIN_PATH=set:${_qt_plugin_dir}")
endif()

# --- MODBUS 目标数据模型、持久化与旧配置迁移测试（v2.12 Task 1）---
# 编入产品源码 ModbusTargetStore.cpp（纯头文件数据模型 ModbusTargetTypes.h 随含）+
#     ConfigStore.cpp（SQLite 持久化）+ DeviceRegistry/Codec（迁移读取设备档案端点）；
#     ModbusTargetStore.cpp 经 ModbusBackend.h 复用寄存器类型映射，需链 SerialBus/lwserverbase。
add_executable(tst_modbus_target_store
    modbus/tst_modbus_target_store.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/ModbusTool/ModbusTargetStore.cpp
    ${CMAKE_SOURCE_DIR}/src/device/DeviceRegistry.cpp
    ${CMAKE_SOURCE_DIR}/src/device/DeviceProfileCodec.cpp
    ${CMAKE_SOURCE_DIR}/src/config/ConfigStore.cpp
)
target_include_directories(tst_modbus_target_store PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(tst_modbus_target_store PRIVATE
    Qt6::Core Qt6::SerialBus Qt6::Sql Qt6::Test
    lwserverbase
)
add_test(NAME tst_modbus_target_store COMMAND tst_modbus_target_store)
if(_qt_bin_dir)
    set_tests_properties(tst_modbus_target_store PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${_qt_bin_dir};QT_PLUGIN_PATH=set:${_qt_plugin_dir}")
endif()

# --- MODBUS 轮询调度器 + 内存数据表纯逻辑测试（v2.12 Task 2）---
# 仿 tst_ws_event_types 注册块：假时钟经参数注入、派发经返回值，无 IO 无事件循环；
# 编入产品源码 ModbusScheduler.cpp/ModbusDataStore.cpp。ModbusTargetTypes.h 引用
# QModbusDataUnit（RegisterType 枚举来自 SerialBus 头），故在 Core/Test 之外加链 SerialBus。
add_executable(tst_modbus_scheduler
    modbus/tst_modbus_scheduler.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/ModbusTool/ModbusScheduler.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/ModbusTool/ModbusDataStore.cpp
)
target_include_directories(tst_modbus_scheduler PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(tst_modbus_scheduler PRIVATE
    Qt6::Core Qt6::SerialBus Qt6::Test
)
add_test(NAME tst_modbus_scheduler COMMAND tst_modbus_scheduler)
if(_qt_bin_dir)
    set_tests_properties(tst_modbus_scheduler PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- MODBUS 双栏页面布局回归（v2.12 Task 3）---
# 仿 tst_ws_page_layout 注册块（Widget 组装层直测）：编入 ModbusWidget/Backend 与两视图模型
# 及其数据源；SerialBus（QModbusDataUnit/QModbusTcpClient）+ lwserverbase（ServiceTask）
# 链接闭包沿用既有 Modbus 后端与 ws 块口径，Sql 覆盖 ConfigStore/DeviceRegistry。
add_executable(tst_modbus_page
    modbus/tst_modbus_page.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/ModbusTool/ModbusWidget.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/ModbusTool/ModbusBackend.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/ModbusTool/ModbusScheduler.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/ModbusTool/ModbusTargetListModel.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/ModbusTool/ModbusPointModel.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/ModbusTool/ModbusTargetStore.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/ModbusTool/ModbusDataStore.cpp
    ${CMAKE_SOURCE_DIR}/src/framework/ToolWidget.cpp
    ${CMAKE_SOURCE_DIR}/src/device/DeviceRegistry.cpp
    ${CMAKE_SOURCE_DIR}/src/device/DeviceProfileCodec.cpp
    ${CMAKE_SOURCE_DIR}/src/config/ConfigStore.cpp
)
target_include_directories(tst_modbus_page PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(tst_modbus_page PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::SerialBus Qt6::Sql Qt6::Test
    lwserverbase
)
add_test(NAME tst_modbus_page COMMAND tst_modbus_page)
if(_qt_bin_dir)
    set_tests_properties(tst_modbus_page PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${_qt_bin_dir};QT_PLUGIN_PATH=set:${_qt_plugin_dir}")
endif()

# --- MODBUS 本机环回集成（v2.12 Task 4）：QModbusTcpServer 真轮询/写生效/掉线恢复 ---
# 编入产品源码 ModbusBackend.cpp（调度器驱动的传输执行器）+ ModbusScheduler.cpp +
#     ModbusDataStore.cpp；QModbusTcpClient/Server 经 SerialBus，ServiceTask 壳经
#     lwserverbase（含 lwlog 引用）；无 Widget/QPA，GUILESS 事件循环即可。
add_executable(tst_modbus_loopback
    modbus/tst_modbus_loopback.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/ModbusTool/ModbusBackend.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/ModbusTool/ModbusScheduler.cpp
    ${CMAKE_SOURCE_DIR}/src/tools/ModbusTool/ModbusDataStore.cpp
)
target_include_directories(tst_modbus_loopback PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(tst_modbus_loopback PRIVATE
    Qt6::Core Qt6::Network Qt6::SerialBus Qt6::Test
    lwserverbase
)
add_test(NAME tst_modbus_loopback COMMAND tst_modbus_loopback)
if(_qt_bin_dir)
    set_tests_properties(tst_modbus_loopback PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()
# --- 本地文件搜索（FileSearch 纯函数 + FileSearchEngine 后台扫描）---
add_executable(tst_file_search
    file_search/tst_file_search.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/FileSearch.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/FileSearchEngine.cpp
)
target_include_directories(tst_file_search PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(tst_file_search PRIVATE Qt6::Core Qt6::Concurrent Qt6::Test)
add_test(NAME tst_file_search COMMAND tst_file_search)
if(_qt_bin_dir)
    set_tests_properties(tst_file_search PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()

# --- 部署前预检（DeployPreview 纯逻辑 + DeployPreviewRunner 远端枚举）---
# 编入产品源码 DeployPreview.cpp（分类/合并/装配）+ DeployPreviewRunner.cpp
# （QtConcurrent 远端列举，故链 Qt6::Concurrent）+ DirCompare.cpp（元数据口径复用）。
add_executable(tst_deploy_preview
    deploy/tst_deploy_preview.cpp
    ${CMAKE_SOURCE_DIR}/src/deploy/DeployPreview.cpp
    ${CMAKE_SOURCE_DIR}/src/deploy/DeployPreviewRunner.cpp
    ${CMAKE_SOURCE_DIR}/src/ui/DirCompare.cpp
)
target_include_directories(tst_deploy_preview PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(tst_deploy_preview PRIVATE Qt6::Core Qt6::Concurrent Qt6::Test)
add_test(NAME tst_deploy_preview COMMAND tst_deploy_preview)
if(_qt_bin_dir)
    set_tests_properties(tst_deploy_preview PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin_dir}")
endif()
