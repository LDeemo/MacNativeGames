/* Breath of the Wild 1.9.0: the 辅助功能 page (first tab) and the 添加物品 page. */
#pragma once
#include "botw_assists.h"
#include "botw_item_catalog.h"

static void settings_botw_extra_rows(NSMutableArray<TOTKSettingRow *> *rows) {
    TOTKSettingRow *day = settings_row(settings_text("昼夜长度", "Day length"),
        @[@"24 分钟", @"48 分钟", @"72 分钟", @"96 分钟"], @[@1, @2, @3, @4],
        ^int{ return botw_day_mul(); }, ^(int v){ botw_day_mul_set(v); });
    day.page = SETTINGS_PAGE_ASSISTS; [rows addObject:day];
    TOTKSettingRow *hour = settings_row(settings_text("当前时刻", "Time of day"), nil, nil,
        ^int{ return botw_time_hour(); }, ^(int v){ botw_time_set_hour(v); });
    hour.sliderMin = 0; hour.sliderMax = 23; hour.page = SETTINGS_PAGE_ASSISTS; [rows addObject:hour];
    TOTKSettingRow *freeze = settings_row(settings_text("冻结时间", "Freeze time"), nil, nil,
        ^int{ return botw_time_freeze(); }, ^(int v){ botw_time_freeze_set(v); });
    freeze.page = SETTINGS_PAGE_ASSISTS; [rows addObject:freeze];
    TOTKSettingRow *moon = [TOTKSettingRow new];
    moon.title = settings_text("立即血月", "Blood moon now");
    moon.text = ^NSString *{ return botw_blood_pending() ? settings_text("关掉设置后，在野外开始", "Starts in the field after this panel closes") : settings_text("走游戏自己的血月", "The game's own blood moon"); };
    moon.buttonTitle = settings_text("开始", "Start");
    moon.buttonAction = ^{ botw_blood_request(); };
    moon.page = SETTINGS_PAGE_ASSISTS; [rows addObject:moon];
    NSArray *old = @[
        @[settings_text("无限精力", "Infinite stamina"), @(BOTW_ASSIST_STAMINA)],
        @[settings_text("箭矢不消耗", "Infinite arrows"), @(BOTW_ASSIST_ARROWS)],
        @[settings_text("武器不掉耐久", "Unbreakable weapons"), @(BOTW_ASSIST_WEAR)],
        @[settings_text("无限生命", "God mode"), @(BOTW_ASSIST_GOD)],
        @[settings_text("一击必杀", "One-hit kill"), @(BOTW_ASSIST_ONEHIT)],
        @[settings_text("无限卢比", "Infinite rupees"), @(BOTW_ASSIST_RUPEES)],
        @[settings_text("无声林克", "Silent Link"), @(BOTW_ASSIST_SILENT)],
        @[settings_text("马匹更好控制", "Improved horse"), @(BOTW_ASSIST_HORSE)],
        @[settings_text("地图显示全部地点", "Show every shrine, tower, stable and lab"), @(BOTW_ASSIST_PLACES)],
    ];
    for (NSArray *one in old) {
        unsigned bit = [one[1] unsignedIntValue];
        TOTKSettingRow *r = settings_row(one[0], nil, nil, ^int{ return botw_assist_on(bit); }, ^(int v){ botw_assist_set(bit, v); botw_assist_save(); });
        r.page = SETTINGS_PAGE_ASSISTS; [rows addObject:r];
    }
    TOTKSettingRow *weather = settings_row(settings_text("天气", "Weather"),
        @[settings_text("自动", "Automatic"), settings_text("无雨", "No rain"), settings_text("无雷雨", "No thunderstorms"),
          settings_text("晴", "Clear"), settings_text("阴", "Cloudy"), settings_text("雨", "Rain"), settings_text("大雨", "Heavy rain"),
          settings_text("雪", "Snow"), settings_text("大雪", "Heavy snow"), settings_text("雷雨", "Thunderstorm"),
          settings_text("雷雨夹雨", "Thunder rain"), settings_text("太阳雨", "Rain in sunshine")],
        @[@0,@1,@2,@3,@4,@5,@6,@7,@8,@9,@10,@11],
        ^int{ return botw_weather(); }, ^(int v){ botw_weather_set(v); });
    weather.page = SETTINGS_PAGE_ASSISTS; [rows addObject:weather];

    /* 0 waits for a category. 1..7 are the catalog's cats; 8 is every item. */
    static int category = 0, amount = 1;
    TOTKSettingRow *cat = settings_row(settings_text("类别", "Category"),
        @[settings_text("请选择类别", "Choose a category"), settings_text("武器", "Weapons"), settings_text("弓", "Bows"),
          settings_text("盾", "Shields"), settings_text("箭矢", "Arrows"), settings_text("防具", "Armour"),
          settings_text("素材", "Materials"), settings_text("小动物和精灵", "Critters and fairies"), settings_text("全部", "All")],
        @[@0, @1, @2, @3, @4, @5, @6, @7, @8],
        ^int{ return category; }, ^(int v){
            if (v == category) return;
            category = v;
            dispatch_async(dispatch_get_main_queue(), ^{ settings_rebuild(); });
        });
    cat.page = SETTINGS_PAGE_ITEMS; [rows addObject:cat];
    TOTKSettingRow *n = settings_row(settings_text("数量", "Amount"), nil, nil, ^int{ return amount; }, ^(int v){ amount = v < 1 ? 1 : v > 99 ? 99 : v; });
    n.sliderMin = 1; n.sliderMax = 99; n.page = SETTINGS_PAGE_ITEMS; [rows addObject:n];
    if (category == 0) {
        TOTKSettingRow *hint = settings_fixed(settings_text("物品", "Items"), settings_text("选好类别后，名字会铺在下面", "The names appear below once a category is chosen"));
        hint.page = SETTINGS_PAGE_ITEMS; [rows addObject:hint];
    }
    for (unsigned i = 0; i < sizeof k_botw_catalog / sizeof k_botw_catalog[0]; i++) {
        if (category != 8 && k_botw_catalog[i].cat != category) continue;
        const char *actor = k_botw_catalog[i].actor;
        int stack = k_botw_catalog[i].stack, value = k_botw_catalog[i].value;
        TOTKSettingRow *one = [TOTKSettingRow new];
        one.title = [NSString stringWithUTF8String:k_botw_catalog[i].name];
        one.text = ^NSString *{ return @""; };
        one.buttonTitle = settings_text("添加", "Add");
        one.buttonAction = ^{ botw_item_ask(actor, amount, stack, value); };
        one.page = SETTINGS_PAGE_ITEMS;
        [rows addObject:one];
    }
}
