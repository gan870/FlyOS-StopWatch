// i18n.hpp - 简体中文 / 繁體中文 / English 三语字符串表
//
// 设计要点：
//   * 单一数据源（X-Macro）：新增一条文案只写一行，三种语言不可能写错位置而漂移。
//   * 全部 constexpr，落在 .rodata，设备上不占 RAM、不动态分配。
//   * 格式化不分配内存，写进调用方给的定长缓冲区（嵌入式友好）。
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace m5sw::i18n {

enum class Lang : std::uint8_t { ZhHans = 0, ZhHant = 1, En = 2 };
inline constexpr std::size_t kLangCount = 3;

// clang-format off
#define M5SW_STRING_TABLE(X)                                                          \
    X(BootStarting,      "正在启动",      "正在啟動",      "Starting up")             \
    X(BootWelcome,       "欢迎来到新世界","歡迎來到新世界","Welcome to the new world") \
    X(BootReady,         "系统就绪",      "系統就緒",      "System ready")            \
    X(BootNetwork,       "正在连接网络",  "正在連線網路",  "Connecting to network")    \
    X(HomeApps,          "应用",          "應用",          "Apps")                    \
    X(CtrlCenter,        "控制中心",      "控制中心",      "Control Center")          \
    X(CtrlSyncTime,      "同步时间",      "同步時間",      "Sync time")               \
    X(CtrlPullHint,      "向上滑动收起",  "向上滑動收起",  "Swipe up to close")       \
    X(TapIconToOpen,     "点图标进入",    "點圖標進入",    "Tap the icon to open")    \
    X(CtrlNetwork,       "网络",          "網路",          "Network")                 \
    X(HomeToday,         "今天",          "今天",          "Today")                   \
    X(AppClock,          "时钟",          "時鐘",          "Clock")                   \
    X(AppWifi,           "无线网络",      "無線網路",      "Wi-Fi")                   \
    X(AppBluetooth,      "蓝牙",          "藍牙",          "Bluetooth")               \
    X(AppGallery,        "图库",          "圖庫",          "Gallery")                 \
    X(AppMusic,          "音乐",          "音樂",          "Music")                   \
    X(AppBrowser,        "浏览器",        "瀏覽器",        "Browser")                 \
    X(AppSettings,       "设置",          "設定",          "Settings")                \
    X(ClockStopwatch,    "秒表",          "碼錶",          "Stopwatch")               \
    X(ClockStart,        "开始",          "開始",          "Start")                   \
    X(ClockStop,         "停止",          "停止",          "Stop")                    \
    X(ClockLap,          "计次",          "計次",          "Lap")                     \
    X(ClockReset,        "归零",          "歸零",          "Reset")                   \
    X(ClockAlarm,        "闹钟",          "鬧鐘",          "Alarm")                   \
    X(ClockModeDial,     "刻度",          "刻度",          "Dial")                    \
    X(BtUnavailable,     "不可用",        "不可用",        "Unavailable")              \
    X(ClockModeTimer,    "计时",          "計時",          "Timer")                   \
    X(NetLinkBusy,       "连接中",        "連線中",        "Connecting")              \
    X(NetLinkFail,       "连接失败",      "連線失敗",      "Connect failed")          \
    X(NetRetry,          "再试一次",      "再試一次",      "Retry")                   \
    X(Remaining,        "剩余",          "剩餘",          "Left")                     \
    X(Charging,          "充电中",        "充電中",        "Charging")                \
    X(NotCharging,       "未充电",        "未充電",        "Not charging")            \
    X(ClockAlarmOff,     "闹钟已关闭",    "鬧鐘已關閉",    "Alarm off")               \
    X(NetWifi,           "无线网络",      "無線網路",      "Wi-Fi")                   \
    X(NetScan,           "扫描",          "掃描",          "Scan")                    \
    X(NetScanning,       "正在扫描…",     "正在掃描…",     "Scanning...")             \
    X(NetNoNetworks,     "未发现网络",    "未發現網路",    "No networks found")       \
    X(NetConnecting,     "正在连接 {0}",  "正在連線 {0}",  "Connecting to {0}")       \
    X(NetConnected,      "已连接",        "已連線",        "Connected")               \
    X(NetDisconnected,   "未连接",        "未連線",        "Disconnected")            \
    X(NetPassword,       "请输入密码",    "請輸入密碼",    "Enter password")          \
    X(NetConnect,        "连接",          "連線",          "Connect")                 \
    X(NetForget,         "断开并忘记",    "中斷並忘記",    "Disconnect and forget")   \
    X(NetIpAddress,      "IP 地址",       "IP 位址",       "IP address")              \
    X(NetSignal,         "信号",          "訊號",          "Signal")                  \
    X(NetSaved,          "已保存",        "已儲存",        "Saved")                   \
    X(NetSecure,         "加密",          "加密",          "Secured")                 \
    X(NetOpen,           "开放",          "開放",          "Open")                    \
    X(NetWrongPassword,  "密码错误",      "密碼錯誤",      "Wrong password")          \
    X(BtOn,              "已开启",        "已開啟",        "On")                      \
    X(BtOff,             "已关闭",        "已關閉",        "Off")                     \
    X(BtSearching,       "正在搜索设备…", "正在搜尋裝置…", "Searching for devices...") \
    X(BtPaired,          "已配对设备",    "已配對裝置",    "Paired devices")          \
    X(BtAvailable,       "可用设备",      "可用裝置",      "Available devices")       \
    X(BtPairing,         "正在配对 {0}",  "正在配對 {0}",  "Pairing with {0}")        \
    X(BtNoDevices,       "没有发现设备",  "沒有發現裝置",  "No devices found")        \
    X(BtAdvertise,       "可被发现",      "可被發現",      "Discoverable")            \
    X(BtUnpair,          "取消配对",      "取消配對",      "Unpair")                  \
    X(GalleryEmpty,      "还没有照片",    "還沒有照片",    "No photos yet")           \
    X(GalleryInfo,       "第 {0} / {1} 张", "第 {0} / {1} 張", "Photo {0} of {1}")    \
    X(MusicNowPlaying,   "正在播放 {0}",  "正在播放 {0}",  "Now playing {0}")         \
    X(MusicEmpty,        "没有歌曲",      "沒有歌曲",      "No songs")                \
    X(MusicPlay,         "播放",          "播放",          "Play")                    \
    X(MusicPause,        "暂停",          "暫停",          "Pause")                   \
    X(MusicNext,         "下一首",        "下一首",        "Next")                    \
    X(MusicPrev,         "上一首",        "上一首",        "Previous")                \
    X(MusicVolume,       "音量",          "音量",          "Volume")                  \
    X(MusicLibrary,      "曲库",          "曲庫",          "Library")                 \
    X(MusicNoTrack,      "未在播放",      "未在播放",      "Nothing playing")         \
    X(BrowserLoading,    "正在加载…",     "正在載入…",     "Loading...")              \
    X(BrowserOffline,    "网络不可用",    "網路不可用",    "Network unavailable")     \
    X(BrowserHome,       "主页",          "首頁",          "Home")                    \
    X(BrowserReload,     "刷新",          "重新載入",      "Reload")                  \
    X(BrowserBookmarks,  "书签",          "書籤",          "Bookmarks")               \
    X(BrowserEmptyPage,  "页面为空",      "頁面為空",      "Empty page")              \
    X(BrowserError,      "加载失败",      "載入失敗",      "Load failed")             \
    X(SettingsLanguage,  "语言",          "語言",          "Language")                \
    X(SettingsVolume,    "音量",          "音量",          "Volume")                  \
    X(SettingsBrightness,"亮度",          "亮度",          "Brightness")              \
    X(SettingsWallpaper, "壁纸",          "壁紙",          "Wallpaper")               \
    X(SettingsAbout,     "关于",          "關於",          "About")                   \
    X(SettingsDevice,    "设备",          "裝置",          "Device")                 \
    X(SettingsVersion,   "版本",          "版本",          "Version")                 \
    X(SettingsStorage,   "存储",          "儲存",          "Storage")                 \
    X(SettingsReset,     "恢复默认",      "恢復預設",      "Reset to defaults")       \
    X(LangZhHans,        "简体中文",      "簡體中文",      "Simplified Chinese")      \
    X(LangZhHant,        "繁体中文",      "繁體中文",      "Traditional Chinese")     \
    X(LangEn,            "英文",          "英文",          "English")                 \
    X(CommonBack,        "返回",          "返回",          "Back")                    \
    X(CommonCancel,      "取消",          "取消",          "Cancel")                  \
    X(CommonConfirm,     "确定",          "確定",          "OK")                      \
    X(CommonDelete,      "删除",          "刪除",          "Delete")                  \
    X(CommonClose,       "关闭",          "關閉",          "Close")                   \
    X(CommonOn,          "开",            "開",            "On")                      \
    X(CommonOff,         "关",            "關",            "Off")                     \
    X(CommonYes,         "是",            "是",            "Yes")                     \
    X(CommonNo,          "否",            "否",            "No")                      \
    X(CommonSave,        "保存",          "儲存",          "Save")                    \
    X(CommonDone,        "完成",          "完成",          "Done")                    \
    X(CommonRetry,       "重试",          "重試",          "Retry")                   \
    X(CommonClear,       "清除",          "清除",          "Clear")                   \
    X(CommonLoading,     "请稍候",        "請稍候",        "Please wait")             \
    X(StatusBattery,     "电量 {0}%",     "電量 {0}%",     "Battery {0}%")            \
    X(StatusCharging,    "充电中",        "充電中",        "Charging")                \
    X(StatusWifiOff,     "无网络",        "無網路",        "No network")              \
    X(StatusBtOn,        "蓝牙已开",      "藍牙已開",      "Bluetooth on")            \
    X(StatusBtOff,       "蓝牙已关",      "藍牙已關",      "Bluetooth off")           \
    X(DayMon,            "周一",          "週一",          "Mon")                     \
    X(DayTue,            "周二",          "週二",          "Tue")                     \
    X(DayWed,            "周三",          "週三",          "Wed")                     \
    X(DayThu,            "周四",          "週四",          "Thu")                     \
    X(DayFri,            "周五",          "週五",          "Fri")                     \
    X(DaySat,            "周六",          "週六",          "Sat")                     \
    X(DaySun,            "周日",          "週日",          "Sun")                     \
    X(MonthJan,          "1月",           "1月",           "Jan")                     \
    X(MonthFeb,          "2月",           "2月",           "Feb")                     \
    X(MonthMar,          "3月",           "3月",           "Mar")                     \
    X(MonthApr,          "4月",           "4月",           "Apr")                     \
    X(MonthMay,          "5月",           "5月",           "May")                     \
    X(MonthJun,          "6月",           "6月",           "Jun")                     \
    X(MonthJul,          "7月",           "7月",           "Jul")                     \
    X(MonthAug,          "8月",           "8月",           "Aug")                     \
    X(MonthSep,          "9月",           "9月",           "Sep")                     \
    X(MonthOct,          "10月",          "10月",          "Oct")                     \
    X(MonthNov,          "11月",          "11月",          "Nov")                     \
    X(MonthDec,          "12月",          "12月",          "Dec")                     \
    X(AppPair,           "手机配对",      "手機配對",      "Pair phone")              \
    X(PairScanHint,      "打开手机扫码配对","開啟手機掃碼配對","Scan with phone app")   \
    X(PairWaiting,       "等待扫码",      "等待掃碼",      "Waiting to pair")         \
    X(PairPaired,        "已配对",        "已配對",        "Paired")                  \
    X(PairUnpaired,      "未配对",        "未配對",        "Unpaired")                \
    X(PairNeedWifi,      "请先连接 Wi-Fi","請先連線 Wi-Fi","Connect Wi-Fi first")     \
    X(PairConnectWifi,   "连接 Wi-Fi",    "連線 Wi-Fi",    "Open Wi-Fi")              \
    X(PairUnpair,        "断开配对",      "中斷配對",      "Unpair")                  \
    X(PairNewCode,       "刷新二维码",    "重整QR碼",      "New QR")                  \
    X(PairCode,          "配对码",        "配對碼",        "Code")                    \
    X(PairFindPhone,     "查找手机",      "尋找手機",      "Find phone")              \
    X(PairRinging,       "正在响铃",      "正在響鈴",      "Ringing...")              \
    X(PairPingSent,      "已发送响铃",    "已傳送響鈴",    "Ring sent")               \
    X(AppWeather,        "天气",          "天氣",          "Weather")                 \
    X(WeatherNoData,     "暂无天气",      "暫無天氣",      "No weather")              \
    X(WeatherPairHint,   "配对手机同步天气","配對手機同步天氣","Pair phone for weather")\
    X(WeatherHumidity,   "湿度",          "濕度",          "Humidity")                \
    X(WeatherWind,       "风速",          "風速",          "Wind")                    \
    X(WeatherFeels,      "体感",          "體感",          "Feels")                   \
    X(WeatherAqi,        "空气",          "空氣",          "AQI")                     \
    X(WeatherSunny,      "晴",            "晴",            "Sunny")                   \
    X(WeatherPartly,     "多云",          "多雲",          "Partly")                  \
    X(WeatherCloudy,     "阴",            "陰",            "Cloudy")                  \
    X(WeatherRain,       "雨",            "雨",            "Rain")                    \
    X(WeatherStorm,      "雷雨",          "雷雨",          "Storm")                   \
    X(WeatherSnow,       "雪",            "雪",            "Snow")                    \
    X(WeatherFog,        "雾",            "霧",            "Fog")                     \
    X(WeatherGood,       "优",            "優",            "Good")                    \
    X(WeatherFair,       "良",            "良",            "Fair")                    \
    X(WeatherPoor,       "差",            "差",            "Poor")                    \
    X(WeatherTomorrow,   "明天",          "明天",          "Tmrw")                    \
    X(WeatherDay2,       "后天",          "後天",          "Day 2")                   \
    X(WeatherDay3,       "周后",          "週後",          "Day 3")                   \
    X(WeatherRefresh,    "刷新",          "更新",          "Refresh")                 \
    X(AppMessages,       "消息",          "訊息",          "Messages")                \
    X(MsgEmpty,          "暂无消息",      "暫無訊息",      "No messages")             \
    X(MsgPairHint,       "配对手机收发消息","配對手機收發訊息","Pair for messages")     \
    X(MsgCompose,        "发消息",        "發訊息",        "Compose")                 \
    X(MsgReply,          "回复",          "回覆",          "Reply")                   \
    X(MsgQuickOk,        "好的",          "好的",          "OK")                      \
    X(MsgQuickGotIt,     "知道了",        "知道了",        "Got it")                  \
    X(MsgQuickLater,     "稍后回",        "稍後回",        "Later")                   \
    X(MsgQuickBusy,      "在忙",          "在忙",          "Busy")                    \
    X(MsgSent,           "已发送",        "已傳送",        "Sent")                    \
    X(MsgUnread,         "{0} 未读",      "{0} 未讀",      "{0} unread")              \
    X(MsgPhone,          "手机",          "手機",          "Phone")                   \
    X(SettingsAboutVal,  "Fly OS 2.0",    "Fly OS 2.0",    "Fly OS 2.0")              \
    X(StatusPhoneOn,     "手机已连",      "手機已連",      "Phone linked")            \
    X(StatusPhoneOff,    "未连手机",      "未連手機",      "No phone")                \
    X(ScrollHint,        "上下滑更多",    "上下滑更多",    "Swipe for more")          \
    X(SymbolMode,        "符号",          "符號",          "Sym")                     \
    X(MusicLibraryBtn,   "歌单",          "歌單",          "Tracks")                  \
    X(MusicOutPhone,     "手机",          "手機",          "Phone")                   \
    X(MusicOutWatch,     "手表",          "手錶",          "Watch")                   \
    X(MusicStreaming,    "播放中",        "播放中",        "Playing")                 \
    X(MusicLoading,      "缓冲中…",       "緩衝中…",       "Buffering...")            \
    X(GalleryPhoneTab,   "手机相册",      "手機相簿",      "Phone")                   \
    X(GalleryLocalTab,   "本地",          "本機",          "Local")                   \
    X(GallerySaveBtn,    "保存",          "儲存",          "Save")                    \
    X(GallerySaved,      "已保存",        "已儲存",        "Saved")                   \
    X(GalleryLoading,    "加载图片…",     "載入圖片…",     "Loading...")              \
    X(GalleryNoPhone,    "配对后查看手机图片","配對後檢視手機圖片","Pair for phone photos")\
// clang-format on

enum class Key : std::uint16_t {
#define M5SW_KEY_ENUM(name, hans, hant, en) name,
    M5SW_STRING_TABLE(M5SW_KEY_ENUM)
#undef M5SW_KEY_ENUM
    Count
};

inline constexpr std::size_t kKeyCount = static_cast<std::size_t>(Key::Count);

struct Translation {
    std::string_view hans;
    std::string_view hant;
    std::string_view en;
};

inline constexpr std::array<Translation, kKeyCount> kTranslations = {{
#define M5SW_ROW(name, hans, hant, en) Translation{hans, hant, en},
    M5SW_STRING_TABLE(M5SW_ROW)
#undef M5SW_ROW
}};

constexpr std::string_view tr(Lang lang, Key key) noexcept {
    const Translation& row = kTranslations[static_cast<std::size_t>(key)];
    switch (lang) {
        case Lang::ZhHant:
            return row.hant;
        case Lang::En:
            return row.en;
        case Lang::ZhHans:
            break;
    }
    return row.hans;
}

// 星期 / 月份的工具入口，避免调用方到处 switch。
inline Key day_key(int wday) noexcept {  // 0 = 周日
    static constexpr Key kDays[7] = {Key::DaySun, Key::DayMon, Key::DayTue, Key::DayWed,
                                     Key::DayThu, Key::DayFri, Key::DaySat};
    return kDays[(wday % 7 + 7) % 7];
}

inline Key month_key(int month) noexcept {  // 1..12
    static constexpr Key kMonths[12] = {
        Key::MonthJan, Key::MonthFeb, Key::MonthMar, Key::MonthApr, Key::MonthMay, Key::MonthJun,
        Key::MonthJul, Key::MonthAug, Key::MonthSep, Key::MonthOct, Key::MonthNov, Key::MonthDec};
    const int i = (month - 1) % 12;
    return kMonths[i < 0 ? i + 12 : i];
}

// BCP-47 标记 <-> 枚举。设置页与系统自动判定都走这里。
const char* tag(Lang lang) noexcept;
bool parse_tag(std::string_view tag, Lang& out) noexcept;
Lang next(Lang lang) noexcept;  // 语言切换轮转

// 把 {0}、{1} 替换成 args[i]，直接写进 out[0..cap)，保证 NUL 结尾。
struct FormatResult {
    std::string_view text;
    bool truncated = false;  // 缓冲区不够，输出被截断
};

FormatResult format(char* out, std::size_t cap, std::string_view tmpl,
                    const std::string_view* args, std::size_t argc) noexcept;

}  // namespace m5sw::i18n
