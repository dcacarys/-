/*
 * AppVoiceRecorder — Voice Recording Application implementation
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "AppVoiceRecorder.hpp"
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>
#include <time.h>
#include <math.h>
#include "esp_log.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include "freertos/idf_additions.h"
#include "TF.h"
#include "GlobalVoiceControl.hpp"
#include "SpeechCommandConfig.hpp"
#include "bsp_board_extra.h"
#include "audio_player.h"

static const char *TAG = "VoiceRecorder";
LV_IMG_DECLARE(img_app_voice_recorder);

/* colours */
#define C_BG        lv_color_hex(0x121218)
#define C_BAR       lv_color_hex(0x1A1A28)
#define C_CARD      lv_color_hex(0x1E1E2C)
#define C_CARD_ALT  lv_color_hex(0x222232)
#define C_ACCENT    lv_color_hex(0x2195F6)
#define C_REC       lv_color_hex(0xF44336)
#define C_GREEN     lv_color_hex(0x4CAF50)
#define C_WHITE     lv_color_hex(0xFFFFFF)
#define C_TEXT      lv_color_hex(0xCCCCDD)
#define C_DIM       lv_color_hex(0x888888)
#define C_BTN_BG    lv_color_hex(0x2A2A3A)

#define RECORDINGS_DIR      "/Recordings"
#define SAMPLE_RATE         16000
#define BITS_PER_SAMPLE     16
#define NUM_CHANNELS        1
#define I2S_READ_BUF_SIZE   1024
#define MONO_BUF_SIZE       (I2S_READ_BUF_SIZE / 4)
#define SR_FILE_TASK_STACK  8192

/* WAV header */
#pragma pack(push, 1)
typedef struct {
    char     riff[4]; uint32_t file_size; char wave[4];
    char     fmt[4];  uint32_t fmt_size; uint16_t audio_format;
    uint16_t channels; uint32_t sample_rate; uint32_t byte_rate;
    uint16_t block_align; uint16_t bits_per_sample;
    char     data[4]; uint32_t data_size;
} wav_header_t;
#pragma pack(pop)

static void write_wav_header(FILE *fp, uint32_t data_size)
{
    wav_header_t h;
    memcpy(h.riff,"RIFF",4); memcpy(h.wave,"WAVE",4);
    memcpy(h.fmt,"fmt ",4);  memcpy(h.data,"data",4);
    h.fmt_size=16; h.audio_format=1; h.channels=NUM_CHANNELS;
    h.sample_rate=SAMPLE_RATE; h.bits_per_sample=BITS_PER_SAMPLE;
    h.byte_rate=SAMPLE_RATE*NUM_CHANNELS*(BITS_PER_SAMPLE/8);
    h.block_align=(uint16_t)(NUM_CHANNELS*(BITS_PER_SAMPLE/8));
    h.data_size=data_size; h.file_size=(uint32_t)(36+data_size);
    fseek(fp,0,SEEK_SET); fwrite(&h,sizeof(h),1,fp); fflush(fp);
}

/* ── constructor ── */

AppVoiceRecorder::AppVoiceRecorder()
    : ESP_Brookesia_PhoneApp("Voice Recorder", &img_app_voice_recorder, true)
    , _screen(SCREEN_MAIN), _running(false), _sr_enabled(false), _sr_ready(false), _recognizing(false)
    , _sr_result_pending(false)
    , _recording(false), _record_seconds(0), _vad_level(0.0f)
    , _rec_file(nullptr), _rec_data_bytes(0), _rec_task_handle(nullptr), _sr_file_task_handle(nullptr)
    , _playing(false), _current_playback_index(-1)
    , _top_bar(nullptr), _title_label(nullptr), _content_area(nullptr)
    , _display_w(0), _display_h(0)
    , _vad_bar(nullptr), _vad_label(nullptr)
    , _record_btn(nullptr), _record_btn_label(nullptr), _rec_list(nullptr)
    , _rec_timer_label(nullptr), _rec_level_bar(nullptr), _stop_btn(nullptr)
    , _playback_title(nullptr), _play_btn(nullptr), _play_btn_label(nullptr), _pb_stop_btn(nullptr), _delete_btn(nullptr)
    , _sr_toggle_btn(nullptr), _sr_toggle_label(nullptr), _sr_result_label(nullptr)
    , _ui_timer(nullptr)
{
    memset(_rec_path,0,sizeof(_rec_path));
    memset(_sr_file_path,0,sizeof(_sr_file_path));
    memset(_sr_result_text,0,sizeof(_sr_result_text));
}

AppVoiceRecorder::~AppVoiceRecorder() {}

/* ── lifecycle ── */

bool AppVoiceRecorder::init(void) { return true; }

bool AppVoiceRecorder::run(void)
{
    _running=true; _screen=SCREEN_MAIN;
    ESP_LOGI(TAG,"run: Voice Recorder entering, sr_ready=%d", _sr_ready);
    if (GlobalVoiceControl::instance().isEnabled()) {
        GlobalVoiceControl::instance().setEnabled(false);
    }
    if (TF_Init()!=ESP_OK) ESP_LOGW(TAG,"TF card not available");
    createRecordingsDir();
    if (!_sr_ready) {
        _sr.setCommandPhrases(makeVoiceRecorderCommandPhrases());
        esp_err_t ret = _sr.init([this](SrEvent event, const std::string& text, float vad_level) {
            _vad_level = vad_level;
            switch (event) {
            case SR_EVT_WAKEUP:
                setSrResult(text.empty() ? "Wake word detected" : text.c_str());
                break;
            case SR_EVT_COMMAND: {
                char msg[160];
                snprintf(msg, sizeof(msg), "Command: %s", text.c_str());
                setSrResult(msg);
                break;
            }
            case SR_EVT_TIMEOUT:
                setSrResult("Listening for wake word...");
                break;
            case SR_EVT_ERROR:
                setSrResult(text.empty() ? "Speech recognition error" : text.c_str());
                break;
            default:
                break;
            }
        });
        if (ret == ESP_OK) {
/*
            _sr.setCommands({
                "打开灯",
                "关闭灯",
                "播放音乐",
                "暂停音乐",
                "返回",
                "刷新"
            });
*/
            _sr_ready = true;
            ESP_LOGI(TAG, "run: Speech recognition ready");
        } else {
            ESP_LOGW(TAG, "Speech recognition init failed: %s", esp_err_to_name(ret));
        }
    }
    buildMainUI();
    if (!_ui_timer) _ui_timer=lv_timer_create(uiTimerCb,200,this);
    ESP_LOGI(TAG,"Voice Recorder started");
    return true;
}

bool AppVoiceRecorder::pause(void)
{
    if (_recording) stopRecording();
    if (_playing)   stopPlayback();
    if (_ui_timer)  { lv_timer_del(_ui_timer); _ui_timer=nullptr; }
    return true;
}

bool AppVoiceRecorder::resume(void)
{
    if (!_ui_timer) _ui_timer=lv_timer_create(uiTimerCb,200,this);
    return true;
}

bool AppVoiceRecorder::back(void)
{
    if (_screen==SCREEN_RECORDING) { stopRecording(); clearUI(); buildMainUI(); return true; }
    if (_screen==SCREEN_PLAYBACK)  { stopPlayback();  clearUI(); buildMainUI(); return true; }
    return notifyCoreClosed();
}

bool AppVoiceRecorder::close(void)
{
    _running=false;
    if (_recording) stopRecording();
    if (_playing)   stopPlayback();
    while (_recognizing) vTaskDelay(pdMS_TO_TICKS(20));
    if (_sr_ready)  { _sr.deinit(); _sr_ready=false; }
    if (_ui_timer)  { lv_timer_del(_ui_timer); _ui_timer=nullptr; }
    return true;
}

/* ── TF directory ── */

void AppVoiceRecorder::createRecordingsDir(void)
{
    char dir[256]; snprintf(dir,sizeof(dir),"%s%s",TF_MOUNT_POINT,RECORDINGS_DIR);
    mkdir(dir,0755);
}

void AppVoiceRecorder::refreshRecordingList(void)
{
    _recordings.clear();
    char dir[256]; snprintf(dir,sizeof(dir),"%s%s",TF_MOUNT_POINT,RECORDINGS_DIR);
    ESP_LOGI(TAG,"refreshRecordingList: dir=%s", dir);
    DIR *d=opendir(dir); if (!d) { ESP_LOGW(TAG,"refreshRecordingList: open dir failed"); return; }
    struct dirent *e;
    while ((e=readdir(d))!=NULL) {
        if (e->d_type==DT_DIR) continue;
        const char *ext=strrchr(e->d_name,'.');
        if (!ext || strcasecmp(ext,".wav")!=0) continue;
        char fp[280]; snprintf(fp,sizeof(fp),"%s/%s",dir,e->d_name);
        struct stat st; if (stat(fp,&st)!=0) continue;
        _recordings.push_back({e->d_name,fp,(size_t)st.st_size});
        ESP_LOGI(TAG,"refreshRecordingList: [%d] %s size=%u", (int)_recordings.size() - 1, fp, (unsigned)st.st_size);
    }
    closedir(d);
    ESP_LOGI(TAG,"refreshRecordingList: total=%d", (int)_recordings.size());
}

/* ── clear UI ── */

void AppVoiceRecorder::clearUI(void)
{
    if (_top_bar)      { lv_obj_del(_top_bar);      _top_bar=nullptr; }
    if (_content_area) { lv_obj_del(_content_area);  _content_area=nullptr; }
    _title_label=_vad_bar=_vad_label=_record_btn=_record_btn_label=_rec_list=nullptr;
    _rec_timer_label=_rec_level_bar=_stop_btn=nullptr;
    _playback_title=_play_btn=_play_btn_label=_pb_stop_btn=_delete_btn=nullptr;
    _sr_toggle_btn=_sr_toggle_label=_sr_result_label=nullptr;
}

/* ── MAIN screen ── */

void AppVoiceRecorder::buildMainUI(void)
{
    _screen=SCREEN_MAIN;
    lv_area_t area=getVisualArea();
    _display_w=area.x2-area.x1; _display_h=area.y2-area.y1;
    int cw=_display_w, ch=_display_h-50, cx=cw/2;

    /* top bar */
    _top_bar=lv_obj_create(lv_scr_act());
    lv_obj_set_size(_top_bar,_display_w,50);
    lv_obj_align(_top_bar,LV_ALIGN_TOP_MID,0,0);
    lv_obj_set_style_bg_color(_top_bar,C_BAR,0);
    lv_obj_set_style_border_width(_top_bar,0,0);
    lv_obj_set_style_radius(_top_bar,0,0);
    lv_obj_clear_flag(_top_bar,LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *bb=lv_btn_create(_top_bar);
    lv_obj_set_size(bb,62,34); lv_obj_align(bb,LV_ALIGN_LEFT_MID,6,0);
    lv_obj_set_style_bg_color(bb,lv_color_hex(0x333344),0);
    lv_obj_set_style_radius(bb,6,0);
    lv_obj_add_event_cb(bb,backBtnCb,LV_EVENT_CLICKED,this);
    lv_obj_t *bbl=lv_label_create(bb);
    lv_label_set_text(bbl,LV_SYMBOL_LEFT" Back");
    lv_obj_set_style_text_font(bbl,&lv_font_montserrat_14,0); lv_obj_center(bbl);

    _title_label=lv_label_create(_top_bar);
    lv_label_set_text(_title_label,"Voice Recorder");
    lv_obj_set_style_text_color(_title_label,C_WHITE,0);
    lv_obj_set_style_text_font(_title_label,&lv_font_montserrat_18,0);
    lv_obj_center(_title_label);

    /* content area */
    _content_area=lv_obj_create(lv_scr_act());
    lv_obj_set_size(_content_area,_display_w,ch);
    lv_obj_align(_content_area,LV_ALIGN_TOP_MID,0,50);
    lv_obj_set_style_bg_color(_content_area,C_BG,0);
    lv_obj_set_style_border_width(_content_area,0,0);
    lv_obj_set_style_radius(_content_area,0,0);
    lv_obj_set_style_pad_all(_content_area,0,0);
    lv_obj_clear_flag(_content_area,LV_OBJ_FLAG_SCROLLABLE);

    /* VAD label */
    _vad_label=lv_label_create(_content_area);
    lv_label_set_text(_vad_label,"Audio Level");
    lv_obj_set_style_text_color(_vad_label,C_DIM,0);
    lv_obj_set_style_text_font(_vad_label,&lv_font_montserrat_12,0);
    lv_obj_align(_vad_label,LV_ALIGN_TOP_MID,0,16);

    /* VAD bar bg */
    lv_obj_t *vad_bg=lv_obj_create(_content_area);
    lv_obj_set_size(vad_bg,cw-80,12); lv_obj_set_pos(vad_bg,40,38);
    lv_obj_set_style_bg_color(vad_bg,lv_color_hex(0x333344),0);
    lv_obj_set_style_border_width(vad_bg,0,0);
    lv_obj_set_style_radius(vad_bg,6,0);
    lv_obj_clear_flag(vad_bg,LV_OBJ_FLAG_SCROLLABLE);

    _vad_bar=lv_obj_create(vad_bg);
    lv_obj_set_size(_vad_bar,4,12); lv_obj_set_pos(_vad_bar,0,0);
    lv_obj_set_style_bg_color(_vad_bar,C_GREEN,0);
    lv_obj_set_style_border_width(_vad_bar,0,0);
    lv_obj_set_style_radius(_vad_bar,6,0);
    lv_obj_clear_flag(_vad_bar,LV_OBJ_FLAG_SCROLLABLE);

    /* SR toggle button */
    _sr_toggle_btn=lv_btn_create(_content_area);
    lv_obj_set_size(_sr_toggle_btn,220,40); lv_obj_set_pos(_sr_toggle_btn,cx-110,56);
    lv_obj_set_style_bg_color(_sr_toggle_btn,C_BTN_BG,0);
    lv_obj_set_style_radius(_sr_toggle_btn,8,0);
    lv_obj_set_style_border_width(_sr_toggle_btn,0,0);
    lv_obj_add_event_cb(_sr_toggle_btn,srToggleCb,LV_EVENT_CLICKED,this);
    _sr_toggle_label=lv_label_create(_sr_toggle_btn);
    lv_label_set_text(_sr_toggle_label,LV_SYMBOL_MUTE" Voice Recognition: OFF");
    lv_obj_set_style_text_color(_sr_toggle_label,C_DIM,0);
    lv_obj_set_style_text_font(_sr_toggle_label,&lv_font_montserrat_14,0);
    lv_obj_center(_sr_toggle_label);

    /* SR result label */
    _sr_result_label=lv_label_create(_content_area);
    lv_label_set_text(_sr_result_label,"");
    lv_obj_set_style_text_color(_sr_result_label,C_ACCENT,0);
    lv_obj_set_style_text_font(_sr_result_label,&lv_font_montserrat_16,0);
    lv_obj_align(_sr_result_label,LV_ALIGN_TOP_MID,0,102);
    lv_obj_add_flag(_sr_result_label,LV_OBJ_FLAG_HIDDEN);

    /* record button */
    _record_btn=lv_btn_create(_content_area);
    lv_obj_set_size(_record_btn,100,100); lv_obj_set_pos(_record_btn,cx-50,120);
    lv_obj_set_style_radius(_record_btn,50,0);
    lv_obj_set_style_bg_color(_record_btn,C_REC,0);
    lv_obj_set_style_shadow_width(_record_btn,20,0);
    lv_obj_set_style_shadow_opa(_record_btn,60,0);
    lv_obj_add_event_cb(_record_btn,recordBtnCb,LV_EVENT_CLICKED,this);
    _record_btn_label=lv_label_create(_record_btn);
    lv_label_set_text(_record_btn_label,LV_SYMBOL_AUDIO);
    lv_obj_set_style_text_font(_record_btn_label,&lv_font_montserrat_24,0);
    lv_obj_set_style_text_color(_record_btn_label,C_WHITE,0);
    lv_obj_center(_record_btn_label);

    lv_obj_t *hint=lv_label_create(_content_area);
    lv_label_set_text(hint,"Tap to Record");
    lv_obj_set_style_text_color(hint,C_DIM,0);
    lv_obj_set_style_text_font(hint,&lv_font_montserrat_14,0);
    lv_obj_align(hint,LV_ALIGN_TOP_MID,0,228);

    /* recordings */
    lv_obj_t *list_label=lv_label_create(_content_area);
    lv_label_set_text(list_label,"Recordings:");
    lv_obj_set_style_text_color(list_label,C_TEXT,0);
    lv_obj_set_style_text_font(list_label,&lv_font_montserrat_14,0);
    lv_obj_align(list_label,LV_ALIGN_TOP_LEFT,20,258);

    _rec_list=lv_obj_create(_content_area);
    lv_obj_set_size(_rec_list,cw-24,ch-284); lv_obj_set_pos(_rec_list,12,282);
    lv_obj_set_style_bg_color(_rec_list,C_BG,0);
    lv_obj_set_style_border_width(_rec_list,0,0);
    lv_obj_set_style_pad_all(_rec_list,4,0);
    lv_obj_set_scroll_dir(_rec_list,LV_DIR_VER);
    lv_obj_set_scrollbar_mode(_rec_list,LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_flex_flow(_rec_list,LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(_rec_list,LV_FLEX_ALIGN_START,LV_FLEX_ALIGN_CENTER,LV_FLEX_ALIGN_START);

    refreshRecordingList();
    if (_recordings.empty()) {
        lv_obj_t *empty=lv_label_create(_rec_list);
        lv_label_set_text(empty,"No recordings yet");
        lv_obj_set_style_text_color(empty,C_DIM,0);
        lv_obj_set_style_text_font(empty,&lv_font_montserrat_14,0);
        lv_obj_set_style_pad_top(empty,40,0);
        lv_obj_center(empty);
    } else {
        for (size_t i=0;i<_recordings.size();i++) {
            auto &ent=_recordings[i];
            lv_obj_t *row=lv_btn_create(_rec_list);
            lv_obj_set_size(row,cw-32,44);
            lv_obj_set_style_bg_color(row,(i%2)?C_CARD_ALT:C_CARD,0);
            lv_obj_set_style_border_width(row,0,0);
            lv_obj_set_style_radius(row,6,0);
            lv_obj_set_style_pad_left(row,8,0);
            lv_obj_set_style_pad_right(row,8,0);
            lv_obj_add_event_cb(row,listItemCb,LV_EVENT_CLICKED,this);
            lv_obj_set_user_data(row,(void*)(uintptr_t)i);
            lv_obj_t *nl=lv_label_create(row);
            lv_label_set_text(nl,ent.name.c_str());
            lv_obj_set_style_text_color(nl,C_WHITE,0);
            lv_obj_set_style_text_font(nl,&lv_font_montserrat_14,0);
            lv_label_set_long_mode(nl,LV_LABEL_LONG_SCROLL_CIRCULAR);
            lv_obj_set_width(nl,cw-120); lv_obj_align(nl,LV_ALIGN_LEFT_MID,4,0);
            char sz[32];
            if (ent.size<1024) snprintf(sz,sizeof(sz),"%u B",(unsigned)ent.size);
            else if (ent.size<1024*1024) snprintf(sz,sizeof(sz),"%u KB",(unsigned)(ent.size/1024));
            else snprintf(sz,sizeof(sz),"%.1f MB",(double)ent.size/(1024*1024));
            lv_obj_t *sl=lv_label_create(row);
            lv_label_set_text(sl,sz);
            lv_obj_set_style_text_color(sl,C_DIM,0);
            lv_obj_set_style_text_font(sl,&lv_font_montserrat_12,0);
            lv_obj_align(sl,LV_ALIGN_RIGHT_MID,-4,0);
        }
    }
}

/* ── RECORDING screen ── */

void AppVoiceRecorder::buildRecordingUI(void)
{
    _screen=SCREEN_RECORDING;
    if (_title_label) lv_label_set_text(_title_label,"Recording...");
    lv_obj_clean(_content_area);
    _vad_bar=_vad_label=nullptr; _record_btn=_record_btn_label=nullptr; _rec_list=nullptr;

    int cw=_display_w, ch=_display_h-50, cx=cw/2;

    _rec_timer_label=lv_label_create(_content_area);
    lv_label_set_text(_rec_timer_label,"00:00");
    lv_obj_set_style_text_color(_rec_timer_label,C_WHITE,0);
    lv_obj_set_style_text_font(_rec_timer_label,&lv_font_montserrat_48,0);
    lv_obj_align(_rec_timer_label,LV_ALIGN_TOP_MID,0,30);

    lv_obj_t *lvl_bg=lv_obj_create(_content_area);
    lv_obj_set_size(lvl_bg,cw-80,16); lv_obj_set_pos(lvl_bg,40,110);
    lv_obj_set_style_bg_color(lvl_bg,lv_color_hex(0x333344),0);
    lv_obj_set_style_border_width(lvl_bg,0,0); lv_obj_set_style_radius(lvl_bg,8,0);
    lv_obj_clear_flag(lvl_bg,LV_OBJ_FLAG_SCROLLABLE);
    _rec_level_bar=lv_obj_create(lvl_bg);
    lv_obj_set_size(_rec_level_bar,4,16); lv_obj_set_pos(_rec_level_bar,0,0);
    lv_obj_set_style_bg_color(_rec_level_bar,C_REC,0);
    lv_obj_set_style_border_width(_rec_level_bar,0,0); lv_obj_set_style_radius(_rec_level_bar,8,0);
    lv_obj_clear_flag(_rec_level_bar,LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *rec_dot=lv_obj_create(_content_area);
    lv_obj_set_size(rec_dot,16,16); lv_obj_set_pos(rec_dot,cx-70,150);
    lv_obj_set_style_bg_color(rec_dot,C_REC,0);
    lv_obj_set_style_border_width(rec_dot,0,0); lv_obj_set_style_radius(rec_dot,8,0);
    lv_obj_clear_flag(rec_dot,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *rec_text=lv_label_create(_content_area);
    lv_label_set_text(rec_text,"REC");
    lv_obj_set_style_text_color(rec_text,C_REC,0);
    lv_obj_set_style_text_font(rec_text,&lv_font_montserrat_16,0);
    lv_obj_align_to(rec_text,rec_dot,LV_ALIGN_OUT_RIGHT_MID,8,0);

    _stop_btn=lv_btn_create(_content_area);
    lv_obj_set_size(_stop_btn,120,50); lv_obj_set_pos(_stop_btn,cx-60,190);
    lv_obj_set_style_bg_color(_stop_btn,C_REC,0); lv_obj_set_style_radius(_stop_btn,10,0);
    lv_obj_set_style_shadow_width(_stop_btn,12,0); lv_obj_set_style_shadow_opa(_stop_btn,50,0);
    lv_obj_add_event_cb(_stop_btn,stopBtnCb,LV_EVENT_CLICKED,this);
    lv_obj_t *stop_lbl=lv_label_create(_stop_btn);
    lv_label_set_text(stop_lbl,LV_SYMBOL_STOP" STOP");
    lv_obj_set_style_text_font(stop_lbl,&lv_font_montserrat_18,0);
    lv_obj_set_style_text_color(stop_lbl,C_WHITE,0); lv_obj_center(stop_lbl);
}

/* ── PLAYBACK screen ── */

void AppVoiceRecorder::buildPlaybackUI(const char *filename)
{
    _screen=SCREEN_PLAYBACK;
    if (_title_label) {
        const char *bn=strrchr(filename,'/');
        lv_label_set_text(_title_label,bn?bn+1:filename);
    }
    lv_obj_clean(_content_area);
    _vad_bar=_vad_label=nullptr; _record_btn=_record_btn_label=nullptr; _rec_list=nullptr;

    _playback_title=lv_label_create(_content_area);
    lv_label_set_text(_playback_title,filename);
    lv_obj_set_style_text_color(_playback_title,C_WHITE,0);
    lv_obj_set_style_text_font(_playback_title,&lv_font_montserrat_18,0);
    lv_label_set_long_mode(_playback_title,LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_width(_playback_title,_display_w-60);
    lv_obj_align(_playback_title,LV_ALIGN_TOP_MID,0,40);

    lv_obj_t *audio_icon=lv_label_create(_content_area);
    lv_label_set_text(audio_icon,LV_SYMBOL_AUDIO);
    lv_obj_set_style_text_font(audio_icon,&lv_font_montserrat_48,0);
    lv_obj_set_style_text_color(audio_icon,C_ACCENT,0);
    lv_obj_align(audio_icon,LV_ALIGN_CENTER,0,-30);

    lv_obj_t *btn_row=lv_obj_create(_content_area);
    lv_obj_set_size(btn_row,_display_w-32,80);
    lv_obj_align(btn_row,LV_ALIGN_CENTER,0,60);
    lv_obj_set_style_bg_color(btn_row,C_BG,0);
    lv_obj_set_style_border_width(btn_row,0,0); lv_obj_set_style_pad_all(btn_row,0,0);
    lv_obj_set_flex_flow(btn_row,LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(btn_row,LV_FLEX_ALIGN_CENTER,LV_FLEX_ALIGN_CENTER,LV_FLEX_ALIGN_CENTER);

    _play_btn=lv_btn_create(btn_row);
    lv_obj_set_size(_play_btn,80,80); lv_obj_set_style_radius(_play_btn,40,0);
    lv_obj_set_style_bg_color(_play_btn,C_ACCENT,0);
    lv_obj_add_event_cb(_play_btn,playBtnCb,LV_EVENT_CLICKED,this);
    _play_btn_label=lv_label_create(_play_btn);
    lv_label_set_text(_play_btn_label,LV_SYMBOL_PLAY);
    lv_obj_set_style_text_font(_play_btn_label,&lv_font_montserrat_24,0);
    lv_obj_set_style_text_color(_play_btn_label,C_WHITE,0); lv_obj_center(_play_btn_label);

    _pb_stop_btn=lv_btn_create(btn_row);
    lv_obj_set_size(_pb_stop_btn,60,60); lv_obj_set_style_radius(_pb_stop_btn,30,0);
    lv_obj_set_style_bg_color(_pb_stop_btn,C_REC,0);
    lv_obj_add_event_cb(_pb_stop_btn,pbStopBtnCb,LV_EVENT_CLICKED,this);
    lv_obj_t *stop_icon=lv_label_create(_pb_stop_btn);
    lv_label_set_text(stop_icon,LV_SYMBOL_STOP);
    lv_obj_set_style_text_font(stop_icon,&lv_font_montserrat_20,0);
    lv_obj_set_style_text_color(stop_icon,C_WHITE,0); lv_obj_center(stop_icon);

    _delete_btn=lv_btn_create(btn_row);
    lv_obj_set_size(_delete_btn,60,60); lv_obj_set_style_radius(_delete_btn,30,0);
    lv_obj_set_style_bg_color(_delete_btn,lv_color_hex(0x8E2430),0);
    lv_obj_add_event_cb(_delete_btn,deleteBtnCb,LV_EVENT_CLICKED,this);
    lv_obj_t *delete_icon=lv_label_create(_delete_btn);
    lv_label_set_text(delete_icon,LV_SYMBOL_TRASH);
    lv_obj_set_style_text_font(delete_icon,&lv_font_montserrat_20,0);
    lv_obj_set_style_text_color(delete_icon,C_WHITE,0); lv_obj_center(delete_icon);

    lv_obj_t *recog_btn=lv_btn_create(_content_area);
    lv_obj_set_size(recog_btn,150,44);
    lv_obj_align(recog_btn,LV_ALIGN_BOTTOM_MID,0,-26);
    lv_obj_set_style_bg_color(recog_btn,C_GREEN,0);
    lv_obj_set_style_radius(recog_btn,8,0);
    lv_obj_add_event_cb(recog_btn,recognizeBtnCb,LV_EVENT_CLICKED,this);
    lv_obj_t *recog_label=lv_label_create(recog_btn);
    lv_label_set_text(recog_label,LV_SYMBOL_AUDIO" Recognize");
    lv_obj_set_style_text_color(recog_label,C_WHITE,0);
    lv_obj_set_style_text_font(recog_label,&lv_font_montserrat_16,0);
    lv_obj_center(recog_label);

    _sr_result_label=lv_label_create(_content_area);
    lv_label_set_text(_sr_result_label,"");
    lv_obj_set_style_text_color(_sr_result_label,C_ACCENT,0);
    lv_obj_set_style_text_font(_sr_result_label,&lv_font_montserrat_16,0);
    lv_label_set_long_mode(_sr_result_label,LV_LABEL_LONG_WRAP);
    lv_obj_set_width(_sr_result_label,_display_w-40);
    lv_obj_align(_sr_result_label,LV_ALIGN_BOTTOM_MID,0,-78);
    lv_obj_add_flag(_sr_result_label,LV_OBJ_FLAG_HIDDEN);
}

/* ── recording task ── */

void AppVoiceRecorder::recordingTask(void *arg)
{
    AppVoiceRecorder *app=(AppVoiceRecorder*)arg;
    app->_rec_data_bytes=0; app->_record_seconds=0;
    app->_rec_file=fopen(app->_rec_path,"wb");
    if (!app->_rec_file) { ESP_LOGE(TAG,"Failed to create recording file"); app->_recording=false; vTaskDelete(NULL); return; }
    uint8_t zero[44]={0}; fwrite(zero,1,44,app->_rec_file); fflush(app->_rec_file);

    uint8_t i2s_buf[I2S_READ_BUF_SIZE]; int16_t mono_buf[MONO_BUF_SIZE];
    TickType_t start=xTaskGetTickCount(); int cc=0;
    while (app->_recording) {
        size_t rd=0;
        if (bsp_extra_i2s_read(i2s_buf,sizeof(i2s_buf),&rd,pdMS_TO_TICKS(200))!=ESP_OK||rd==0) continue;
        int ms=(int)(rd/4); if (ms>MONO_BUF_SIZE) ms=MONO_BUF_SIZE;
        int16_t *st=(int16_t*)i2s_buf;
        for (int i=0;i<ms;i++) mono_buf[i]=st[i*2];
        size_t wr=fwrite(mono_buf,2,ms,app->_rec_file);
        app->_rec_data_bytes+=(uint32_t)(wr*2);
        float sum=0;
        for (int i=0;i<ms;i++) { float s=mono_buf[i]/32768.0f; sum+=s*s; }
        app->_vad_level=sqrtf(sum/ms)*8.0f; if (app->_vad_level>1.0f) app->_vad_level=1.0f;
        if (++cc%10==0) app->_record_seconds=(int)((xTaskGetTickCount()-start)*portTICK_PERIOD_MS/1000);
        fflush(app->_rec_file);
    }
    write_wav_header(app->_rec_file,app->_rec_data_bytes);
    fclose(app->_rec_file); app->_rec_file=nullptr;
    ESP_LOGI(TAG,"Recording saved: %s (%lu bytes, %d sec)",app->_rec_path,app->_rec_data_bytes,app->_record_seconds);
    vTaskDelete(NULL);
}

void AppVoiceRecorder::startRecording(void)
{
    if (_recording) return;
    if (_sr_enabled) {
        _sr.stop();
        _sr_enabled = false;
    }
    time_t now=time(NULL); struct tm t; localtime_r(&now,&t);
    char fn[64]; strftime(fn,sizeof(fn),"rec_%Y%m%d_%H%M%S.wav",&t);
    snprintf(_rec_path,sizeof(_rec_path),"%s%s/%s",TF_MOUNT_POINT,RECORDINGS_DIR,fn);
    _recording=true; _record_seconds=0; _vad_level=0.0f;
    BaseType_t r=xTaskCreatePinnedToCore(recordingTask,"voice_rec",4096,this,5,&_rec_task_handle,0);
    if (r!=pdPASS) { ESP_LOGE(TAG,"Failed to create recording task"); _recording=false; return; }
    buildRecordingUI();
}

void AppVoiceRecorder::stopRecording(void)
{
    if (!_recording) return;
    _recording=false; vTaskDelay(pdMS_TO_TICKS(300)); _vad_level=0.0f;
}

/* ── playback ── */

void AppVoiceRecorder::openRecording(int index)
{
    ESP_LOGI(TAG,"openRecording: index=%d total=%d", index, (int)_recordings.size());
    if (index<0||index>=(int)_recordings.size()) {
        ESP_LOGW(TAG,"openRecording: invalid index=%d", index);
        return;
    }
    stopPlayback();
    _current_playback_index=index;
    ESP_LOGI(TAG,"openRecording: screen for %s", _recordings[index].path.c_str());
    buildPlaybackUI(_recordings[index].name.c_str());
}

void AppVoiceRecorder::startPlayback(int index)
{
    ESP_LOGI(TAG,"startPlayback: index=%d total=%d", index, (int)_recordings.size());
    if (index<0||index>=(int)_recordings.size()) {
        ESP_LOGW(TAG,"startPlayback: invalid index=%d", index);
        return;
    }
    stopPlayback();
    _current_playback_index=index;
    bsp_extra_player_register_callback(audioEventCb,this);
    esp_err_t ret=bsp_extra_player_play_file(_recordings[index].path.c_str());
    if (ret!=ESP_OK) { ESP_LOGE(TAG,"Failed to play"); return; }
    _playing=true;
    if (_play_btn_label) lv_label_set_text(_play_btn_label,LV_SYMBOL_PAUSE);
    buildPlaybackUI(_recordings[index].name.c_str());
    if (_play_btn_label) lv_label_set_text(_play_btn_label,LV_SYMBOL_PAUSE);
}

void AppVoiceRecorder::stopPlayback(void)
{
    if (!_playing) return;
    ESP_LOGI(TAG,"stopPlayback: index=%d", _current_playback_index);
    audio_player_stop(); _playing=false;
}

void AppVoiceRecorder::setSrResult(const char *text)
{
    snprintf(_sr_result_text,sizeof(_sr_result_text),"%s",text ? text : "");
    _sr_result_pending = true;
}

void AppVoiceRecorder::recognizeRecording(int index)
{
    ESP_LOGI(TAG,"recognizeRecording: request index=%d total=%d recognizing=%d sr_ready=%d",
             index, (int)_recordings.size(), _recognizing, _sr_ready);
    if (index<0||index>=(int)_recordings.size()) {
        ESP_LOGW(TAG,"recognizeRecording: invalid index=%d", index);
        return;
    }
    if (_recognizing) {
        ESP_LOGW(TAG,"recognizeRecording: already recognizing");
        return;
    }
    ESP_LOGI(TAG,"Recognize recording: %s",_recordings[index].path.c_str());
    if (!_sr_ready) {
        setSrResult("Speech recognition is not ready");
        ESP_LOGE(TAG,"Speech recognition is not ready");
        return;
    }
    stopPlayback();
    _current_playback_index=index;
    snprintf(_sr_file_path,sizeof(_sr_file_path),"%s",_recordings[index].path.c_str());
    _recognizing = true;
    setSrResult("Recognizing...");
    ESP_LOGI(TAG,"recognizeRecording: heap before task internal=%lu psram=%lu",
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    BaseType_t r=xTaskCreatePinnedToCore(srFileTask,"sr_file",SR_FILE_TASK_STACK,this,4,
                                         &_sr_file_task_handle,0);
    if (r!=pdPASS) {
        _recognizing=false;
        _sr_file_task_handle=nullptr;
        setSrResult("Failed to start recognition");
        ESP_LOGE(TAG,"recognizeRecording: failed to create sr_file task");
    } else {
        ESP_LOGI(TAG,"recognizeRecording: sr_file task created stack=%d heap internal=%lu psram=%lu",
                 SR_FILE_TASK_STACK,
                 (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    }
}

void AppVoiceRecorder::deleteRecording(int index)
{
    if (index<0||index>=(int)_recordings.size()||_recording||_recognizing) return;
    std::string path = _recordings[index].path;
    stopPlayback();
    if (remove(path.c_str()) == 0) {
        ESP_LOGI(TAG,"Deleted recording: %s",path.c_str());
        _current_playback_index=-1;
        clearUI();
        buildMainUI();
    } else {
        ESP_LOGE(TAG,"Failed to delete recording: %s",path.c_str());
        setSrResult("Delete failed");
    }
}

void AppVoiceRecorder::srFileTask(void *arg)
{
    AppVoiceRecorder *app=(AppVoiceRecorder*)arg;
    ESP_LOGI(TAG,"srFileTask: start path=%s stack_hwm=%u internal=%lu psram=%lu",
             app->_sr_file_path,
             (unsigned)uxTaskGetStackHighWaterMark(NULL),
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    std::string text;
    int command_id = -1;
    esp_err_t ret = app->_sr.recognizeWavFile(app->_sr_file_path, &text, &command_id);
    ESP_LOGI(TAG,"srFileTask: ret=%s command_id=%d text=%s", esp_err_to_name(ret), command_id, text.c_str());
    if (ret == ESP_OK) {
        char msg[160];
        snprintf(msg,sizeof(msg),"Result: %s",text.c_str());
        app->setSrResult(msg);
        ESP_LOGI(TAG,"Recognized file command %d: %s",command_id,text.c_str());
    } else if (ret == ESP_ERR_NOT_FOUND) {
        app->setSrResult("No command recognized");
    } else {
        char msg[192];
        if (!text.empty()) {
            snprintf(msg,sizeof(msg),"Recognition failed: %s (%s)",esp_err_to_name(ret),text.c_str());
        } else {
            snprintf(msg,sizeof(msg),"Recognition failed: %s",esp_err_to_name(ret));
        }
        app->setSrResult(msg);
    }
    app->_recognizing=false;
    app->_sr_file_task_handle=nullptr;
    vTaskDelete(NULL);
}

/* ── callbacks ── */

void AppVoiceRecorder::backBtnCb(lv_event_t *e) { auto *a=(AppVoiceRecorder*)lv_event_get_user_data(e); if(a)a->back(); }
void AppVoiceRecorder::recordBtnCb(lv_event_t *e) {
    if (lv_event_get_code(e)!=LV_EVENT_CLICKED) return;
    auto *a=(AppVoiceRecorder*)lv_event_get_user_data(e);
    if (!a||a->_recording||!TF_IsMounted()) return;
    a->startRecording();
}
void AppVoiceRecorder::stopBtnCb(lv_event_t *e) {
    if (lv_event_get_code(e)!=LV_EVENT_CLICKED) return;
    auto *a=(AppVoiceRecorder*)lv_event_get_user_data(e); if(!a)return;
    a->stopRecording(); a->clearUI(); a->buildMainUI();
}
void AppVoiceRecorder::listItemCb(lv_event_t *e) {
    if (lv_event_get_code(e)!=LV_EVENT_CLICKED) return;
    auto *a=(AppVoiceRecorder*)lv_event_get_user_data(e); if(!a)return;
    int index=(int)(uintptr_t)lv_obj_get_user_data(lv_event_get_target(e));
    ESP_LOGI(TAG,"listItemCb: clicked index=%d", index);
    a->openRecording(index);
}
void AppVoiceRecorder::playBtnCb(lv_event_t *e) {
    if (lv_event_get_code(e)!=LV_EVENT_CLICKED) return;
    auto *a=(AppVoiceRecorder*)lv_event_get_user_data(e); if(!a)return;
    ESP_LOGI(TAG,"playBtnCb: clicked playing=%d current_index=%d", a->_playing, a->_current_playback_index);
    if (a->_playing) {
        if (audio_player_get_state()==AUDIO_PLAYER_STATE_PLAYING) { audio_player_pause(); a->_playing=false; if(a->_play_btn_label)lv_label_set_text(a->_play_btn_label,LV_SYMBOL_PLAY); }
        else { audio_player_resume(); a->_playing=true; if(a->_play_btn_label)lv_label_set_text(a->_play_btn_label,LV_SYMBOL_PAUSE); }
    } else a->startPlayback(a->_current_playback_index);
}
void AppVoiceRecorder::pbStopBtnCb(lv_event_t *e) {
    if (lv_event_get_code(e)!=LV_EVENT_CLICKED) return;
    auto *a=(AppVoiceRecorder*)lv_event_get_user_data(e); if(!a)return;
    a->stopPlayback(); a->clearUI(); a->buildMainUI();
}

void AppVoiceRecorder::deleteBtnCb(lv_event_t *e) {
    if (lv_event_get_code(e)!=LV_EVENT_CLICKED) return;
    auto *a=(AppVoiceRecorder*)lv_event_get_user_data(e); if(!a)return;
    ESP_LOGI(TAG,"deleteBtnCb: clicked current_index=%d", a->_current_playback_index);
    a->deleteRecording(a->_current_playback_index);
}

void AppVoiceRecorder::recognizeBtnCb(lv_event_t *e) {
    if (lv_event_get_code(e)!=LV_EVENT_CLICKED) return;
    auto *a=(AppVoiceRecorder*)lv_event_get_user_data(e); if(!a)return;
    ESP_LOGI(TAG,"recognizeBtnCb: clicked current_index=%d", a->_current_playback_index);
    a->recognizeRecording(a->_current_playback_index);
}

void AppVoiceRecorder::srToggleCb(lv_event_t *e)
{
    if (lv_event_get_code(e)!=LV_EVENT_CLICKED) return;
    auto *a=(AppVoiceRecorder*)lv_event_get_user_data(e); if(!a)return;
    a->_sr_enabled=!a->_sr_enabled;
    if (a->_sr_enabled) {
        if (!a->_sr_ready) {
            a->_sr_enabled=false;
            a->setSrResult("Speech recognition is not ready");
            return;
        }
        esp_err_t ret = a->_sr.start();
        if (ret == ESP_OK) {
            lv_obj_set_style_bg_color(a->_sr_toggle_btn,C_GREEN,0);
            lv_label_set_text(a->_sr_toggle_label,LV_SYMBOL_AUDIO" Voice Recognition: ON");
            lv_obj_set_style_text_color(a->_sr_toggle_label,C_WHITE,0);
            a->setSrResult("Listening for wake word...");
        } else {
            a->_sr_enabled=false;
            char msg[96];
            snprintf(msg,sizeof(msg),"Start failed: %s",esp_err_to_name(ret));
            a->setSrResult(msg);
        }
    } else {
        a->_sr.stop();
        lv_obj_set_style_bg_color(a->_sr_toggle_btn,C_BTN_BG,0);
        lv_label_set_text(a->_sr_toggle_label,LV_SYMBOL_MUTE" Voice Recognition: OFF");
        lv_obj_set_style_text_color(a->_sr_toggle_label,C_DIM,0);
        if (a->_sr_result_label) lv_obj_add_flag(a->_sr_result_label,LV_OBJ_FLAG_HIDDEN);
    }
}

void AppVoiceRecorder::uiTimerCb(lv_timer_t *t)
{
    auto *a=(AppVoiceRecorder*)t->user_data; if(!a||!a->_running)return;
    if (a->_sr_ready && a->_sr_enabled && !a->_recording) {
        a->_vad_level = a->_sr.getVadLevel();
    }
    if (a->_screen==SCREEN_MAIN&&a->_vad_bar) {
        lv_obj_t *p=lv_obj_get_parent(a->_vad_bar);
        if (p) { int w=(int)(a->_vad_level*lv_obj_get_width(p)); if(w<4)w=4; lv_obj_set_width(a->_vad_bar,w); }
    }
    if (a->_screen==SCREEN_RECORDING) {
        if (a->_rec_timer_label) {
            int s=a->_record_seconds; char b[16]; snprintf(b,sizeof(b),"%02d:%02d",s/60,s%60);
            lv_label_set_text(a->_rec_timer_label,b);
        }
        if (a->_rec_level_bar) {
            lv_obj_t *p=lv_obj_get_parent(a->_rec_level_bar);
            if (p) { int w=(int)(a->_vad_level*lv_obj_get_width(p)); if(w<4)w=4; lv_obj_set_width(a->_rec_level_bar,w); }
        }
    }
    if (a->_screen==SCREEN_PLAYBACK&&a->_playing&&audio_player_get_state()==AUDIO_PLAYER_STATE_IDLE) {
        a->_playing=false;
        if (a->_play_btn_label) lv_label_set_text(a->_play_btn_label,LV_SYMBOL_PLAY);
    }
    if (a->_sr_result_pending) {
        a->_sr_result_pending = false;
        if (a->_sr_result_label) {
            lv_label_set_text(a->_sr_result_label,a->_sr_result_text);
            lv_obj_clear_flag(a->_sr_result_label,LV_OBJ_FLAG_HIDDEN);
        }
        if (a->_screen == SCREEN_MAIN && a->_sr_toggle_label && a->_sr_enabled) {
            if (strstr(a->_sr_result_text, "Wake word detected")) {
                lv_label_set_text(a->_sr_toggle_label,LV_SYMBOL_AUDIO" Wake Detected");
                lv_obj_set_style_bg_color(a->_sr_toggle_btn,C_ACCENT,0);
            } else if (strstr(a->_sr_result_text, "Listening for wake word")) {
                lv_label_set_text(a->_sr_toggle_label,LV_SYMBOL_AUDIO" Voice Recognition: ON");
                lv_obj_set_style_bg_color(a->_sr_toggle_btn,C_GREEN,0);
            }
        }
    }
}

void AppVoiceRecorder::audioEventCb(audio_player_cb_ctx_t *ctx)
{
    auto *a=(AppVoiceRecorder*)ctx->user_ctx; if(!a)return;
    switch (ctx->audio_event) {
    case AUDIO_PLAYER_CALLBACK_EVENT_IDLE: a->_playing=false; if(a->_play_btn_label)lv_label_set_text(a->_play_btn_label,LV_SYMBOL_PLAY); break;
    case AUDIO_PLAYER_CALLBACK_EVENT_PLAYING: a->_playing=true; break;
    case AUDIO_PLAYER_CALLBACK_EVENT_PAUSE: a->_playing=false; break;
    default: break;
    }
}
