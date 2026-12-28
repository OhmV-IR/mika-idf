#include "Radio.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "esp_a2dp_api.h"
#include "esp_a2dp_legacy_api.h"
#include "esp_avrc_api.h"
#include "esp_bt.h"
#include "esp_bt_device.h"
#include "esp_bt_main.h"
#include "esp_gap_bt_api.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#include "MikaSound.h"

static constexpr const char* OWN_NAME = "Mika";  // On headphones that show it
static constexpr uint8_t SCAN_LENGTH = 24;       // Times 1.28 seconds: about 31 seconds
static constexpr size_t MOST_WAITING = 32;

namespace {

// A HeadphoneEvent as plain data, which a queue needs
struct Waiting {
    HeadphoneEvent::Type type = HeadphoneEvent::SCAN_ENDED;
    BluetoothAddress address = {};
    int value = 0;
    char name[LINK_LONGEST_NAME + 1] = {};
};

class Radio final : public HeadphoneRadio {
    public:
        void Scan(bool on) override;
        void Connect(const BluetoothAddress& address) override;
        void Disconnect(const BluetoothAddress& address) override;
        void Forget(const BluetoothAddress& address) override;
        void SetVolume(uint8_t volume) override;
        void SetSound(bool on) override;
        void Restart() override;
};

}  // namespace

static Radio s_radio;
static QueueHandle_t s_events;

static std::mutex s_mutex;
static BluetoothAddress s_chosen = {};  // Connect was called for these. No others may pair with a code. Use s_mutex

// ---- Only used by the task of the library that calls the functions below ----

static BluetoothAddress s_connected = {};  // Music can be sent to them
static BluetoothAddress s_no_answer = {};  // They did not even answer the call
static bool s_music_connected = false;
static bool s_buttons_connected = false;   // The second connection, for the buttons and the volume
static bool s_tells_volume = false;        // The headphones said that they do
static std::atomic<uint8_t> s_label = 0;   // Tells answers apart. 0 to 15, and also used by the task that calls Radio

static bool Check(esp_err_t result, const char* action) {
    if (result != ESP_OK) {
        printf("Bluetooth: could not %s (%s)\n", action, esp_err_to_name(result));
    }
    return result == ESP_OK;
}

static uint8_t Next_Label() {
    return s_label.fetch_add(1) % 16;
}

static BluetoothAddress To_Address(const uint8_t* bytes) {
    BluetoothAddress address;
    std::copy_n(bytes, address.size(), address.begin());
    return address;
}

static void Tell(HeadphoneEvent::Type type, const BluetoothAddress& address, int value = 0, const char* name = "") {
    Waiting waiting = {type, address, value, {}};
    strlcpy(waiting.name, Link_CutName(name).c_str(), sizeof(waiting.name));
    if (xQueueSend(s_events, &waiting, 0) != pdTRUE) {
        printf("Bluetooth: too much happens at once\n");
    }
}

static bool Is_Chosen(const BluetoothAddress& address) {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_chosen == address;
}

// ---- Finding and pairing ----

static void Found(const esp_bt_gap_cb_param_t::disc_res_param& result) {
    uint32_t kind = 0;
    int strength = -127;
    char name[ESP_BT_GAP_MAX_BDNAME_LEN + 1] = {};
    for (int i = 0; i < result.num_prop; i++) {
        const esp_bt_gap_dev_prop_t& property = result.prop[i];
        switch (property.type) {
            case ESP_BT_GAP_DEV_PROP_COD:
                memcpy(&kind, property.val, sizeof(kind));
                break;
            case ESP_BT_GAP_DEV_PROP_RSSI:
                strength = *static_cast<int8_t*>(property.val);  // NOLINT(bugprone-signed-char-misuse): it is a number
                break;
            case ESP_BT_GAP_DEV_PROP_BDNAME:
                memcpy(name, property.val, std::min<size_t>(property.len, ESP_BT_GAP_MAX_BDNAME_LEN));
                break;
            case ESP_BT_GAP_DEV_PROP_EIR: {
                auto* const extra = static_cast<uint8_t*>(property.val);
                uint8_t length = 0;
                const uint8_t* text = esp_bt_gap_resolve_eir_data(extra, ESP_BT_EIR_TYPE_CMPL_LOCAL_NAME, &length);
                if (text == nullptr) {
                    text = esp_bt_gap_resolve_eir_data(extra, ESP_BT_EIR_TYPE_SHORT_LOCAL_NAME, &length);
                }
                if (text != nullptr && name[0] == '\0') {
                    memcpy(name, text, std::min<size_t>(length, ESP_BT_GAP_MAX_BDNAME_LEN));
                }
                break;
            }
        }
    }
    // Headphones and speakers, not phones or keyboards
    if (esp_bt_gap_is_valid_cod(kind) && ((esp_bt_gap_get_cod_srvc(kind) & ESP_BT_COD_SRVC_RENDERING) != 0 ||
                                          esp_bt_gap_get_cod_major_dev(kind) == ESP_BT_COD_MAJOR_DEV_AV)) {
        Tell(HeadphoneEvent::FOUND, To_Address(result.bda), strength, name);
    }
}

static void Gap_Event(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t* param) {
    switch (event) {
        case ESP_BT_GAP_DISC_RES_EVT:
            Found(param->disc_res);
            break;
        case ESP_BT_GAP_DISC_STATE_CHANGED_EVT:
            if (param->disc_st_chg.state == ESP_BT_GAP_DISCOVERY_STOPPED) {
                Tell(HeadphoneEvent::SCAN_ENDED, {});
            }
            break;
        case ESP_BT_GAP_READ_REMOTE_NAME_EVT:
            if (param->read_rmt_name.stat == ESP_BT_STATUS_SUCCESS) {
                Tell(HeadphoneEvent::NAMED, To_Address(param->read_rmt_name.bda), 0,
                     reinterpret_cast<const char*>(param->read_rmt_name.rmt_name));
            }
            break;
        case ESP_BT_GAP_AUTH_CMPL_EVT:
            if (param->auth_cmpl.stat != ESP_BT_STATUS_SUCCESS) {
                Tell(HeadphoneEvent::PAIR_FAILED, To_Address(param->auth_cmpl.bda));
            }
            break;
        case ESP_BT_GAP_PIN_REQ_EVT: {  // Headphones from before 2007
            esp_bt_pin_code_t pin = {'0', '0', '0', '0'};
            esp_bt_gap_pin_reply(param->pin_req.bda, Is_Chosen(To_Address(param->pin_req.bda)), 4, pin);
            break;
        }
        case ESP_BT_GAP_CFM_REQ_EVT:
            esp_bt_gap_ssp_confirm_reply(param->cfm_req.bda, Is_Chosen(To_Address(param->cfm_req.bda)));
            break;
        case ESP_BT_GAP_ACL_CONN_CMPL_STAT_EVT:
            if (param->acl_conn_cmpl_stat.stat == ESP_BT_STATUS_SUCCESS) {
                s_no_answer = {};
            } else {
                s_no_answer = To_Address(param->acl_conn_cmpl_stat.bda);
            }
            break;
        default:
            break;
    }
}

// ---- Buttons and volume ----

static void Want_Volume_Changes() {
    esp_avrc_ct_send_register_notification_cmd(Next_Label(), ESP_AVRC_RN_VOLUME_CHANGE, 0);
}

// The two connections come in any order
static void Tell_Of_Volume() {
    if (s_tells_volume && s_music_connected) {
        Tell(HeadphoneEvent::HAS_VOLUME, s_connected);
    }
}

static void Controller_Event(esp_avrc_ct_cb_event_t event, esp_avrc_ct_cb_param_t* param) {
    switch (event) {
        case ESP_AVRC_CT_CONNECTION_STATE_EVT:
            s_buttons_connected = param->conn_stat.connected;
            s_tells_volume = false;
            if (s_buttons_connected) {
                esp_avrc_ct_send_get_rn_capabilities_cmd(Next_Label());
            }
            break;
        case ESP_AVRC_CT_GET_RN_CAPABILITIES_RSP_EVT:
            if (esp_avrc_rn_evt_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_TEST, &param->get_rn_caps_rsp.evt_set,
                                                   ESP_AVRC_RN_VOLUME_CHANGE)) {
                s_tells_volume = true;
                Want_Volume_Changes();
                Tell_Of_Volume();
            }
            break;
        case ESP_AVRC_CT_CHANGE_NOTIFY_EVT:
            if (param->change_ntf.event_id == ESP_AVRC_RN_VOLUME_CHANGE) {
                Tell(HeadphoneEvent::VOLUME, s_connected, param->change_ntf.event_parameter.volume);
                Want_Volume_Changes();  // Each request is for one change
            }
            break;
        default:
            break;
    }
}

static void Target_Event(esp_avrc_tg_cb_event_t event, esp_avrc_tg_cb_param_t* param) {
    if (event != ESP_AVRC_TG_PASSTHROUGH_CMD_EVT || param->psth_cmd.key_state != ESP_AVRC_PT_CMD_STATE_PRESSED) {
        return;
    }
    switch (param->psth_cmd.key_code) {
        case ESP_AVRC_PT_CMD_PLAY:
            Tell(HeadphoneEvent::BUTTON, s_connected, LINK_BUTTON_PLAY);
            break;
        case ESP_AVRC_PT_CMD_PAUSE:
        case ESP_AVRC_PT_CMD_STOP:
            Tell(HeadphoneEvent::BUTTON, s_connected, LINK_BUTTON_PAUSE);
            break;
        case ESP_AVRC_PT_CMD_FORWARD:
            Tell(HeadphoneEvent::BUTTON, s_connected, LINK_BUTTON_NEXT);
            break;
        case ESP_AVRC_PT_CMD_BACKWARD:
            Tell(HeadphoneEvent::BUTTON, s_connected, LINK_BUTTON_PREVIOUS);
            break;
        default:
            break;
    }
}

// ---- Music ----

static void Music_Event(esp_a2d_cb_event_t event, esp_a2d_cb_param_t* param) {
    switch (event) {
        case ESP_A2D_CONNECTION_STATE_EVT: {
            const BluetoothAddress address = To_Address(param->conn_stat.remote_bda);
            if (param->conn_stat.state == ESP_A2D_CONNECTION_STATE_CONNECTED) {
                s_connected = address;
                s_music_connected = true;
                esp_bt_gap_set_scan_mode(ESP_BT_NON_CONNECTABLE, ESP_BT_NON_DISCOVERABLE);
                Tell(HeadphoneEvent::CONNECTED, address);
                esp_bt_gap_read_remote_name(param->conn_stat.remote_bda);
                Tell_Of_Volume();
            } else if (param->conn_stat.state == ESP_A2D_CONNECTION_STATE_DISCONNECTED) {
                if (address == s_connected) {
                    s_music_connected = false;
                    MikaSound_Pause();
                }
                // Headphones that were used before can connect by themselves, but the chip does not show up in lists
                esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE, ESP_BT_NON_DISCOVERABLE);
                Tell(HeadphoneEvent::DISCONNECTED, address, s_no_answer == address ? 1 : 0);
            }
            break;
        }
        case ESP_A2D_MEDIA_CTRL_ACK_EVT: {
            const bool worked = param->media_ctrl_stat.status == ESP_A2D_MEDIA_CTRL_ACK_SUCCESS;
            if (param->media_ctrl_stat.cmd == ESP_A2D_MEDIA_CTRL_CHECK_SRC_RDY && worked) {
                esp_a2d_media_ctrl(ESP_A2D_MEDIA_CTRL_START);
            } else if (param->media_ctrl_stat.cmd == ESP_A2D_MEDIA_CTRL_START && worked) {
                Tell(HeadphoneEvent::SOUND_ON, s_connected);
            } else if (!worked && param->media_ctrl_stat.cmd != ESP_A2D_MEDIA_CTRL_SUSPEND) {
                Tell(HeadphoneEvent::SOUND_OFF, s_connected);
            }
            break;
        }
        case ESP_A2D_AUDIO_STATE_EVT:
            if (param->audio_stat.state != ESP_A2D_AUDIO_STATE_STARTED) {
                MikaSound_Pause();
                Tell(HeadphoneEvent::SOUND_OFF, s_connected);
            }
            break;
        default:
            break;
    }
}

// Asks for a few milliseconds of sound, several times in a row, about every 30 ms
static int32_t Get_Sound(uint8_t* data, int32_t bytes) {
    if (data == nullptr || bytes <= 0) {
        return 0;
    }
    MikaSound_Read(reinterpret_cast<Frame*>(data), bytes / sizeof(Frame));
    return bytes;
}

// ---- What ChipLogic asks ----

namespace {

void Radio::Scan(bool on) {
    if (on) {
        if (!Check(esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY, SCAN_LENGTH, 0), "look for headphones")) {
            Tell(HeadphoneEvent::SCAN_ENDED, {});
        }
    } else {
        Check(esp_bt_gap_cancel_discovery(), "stop looking");
    }
}

void Radio::Connect(const BluetoothAddress& address) {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_chosen = address;
    }
    BluetoothAddress copy = address;  // The library wants to be able to change it
    if (!Check(esp_a2d_source_connect(copy.data()), "connect")) {
        Tell(HeadphoneEvent::DISCONNECTED, address);
    }
}

void Radio::Disconnect(const BluetoothAddress& address) {
    BluetoothAddress copy = address;
    Check(esp_a2d_source_disconnect(copy.data()), "disconnect");
}

void Radio::Forget(const BluetoothAddress& address) {
    BluetoothAddress copy = address;
    esp_bt_gap_remove_bond_device(copy.data());  // Fails if they were never paired, which is fine
}

void Radio::SetVolume(uint8_t volume) {
    Check(esp_avrc_ct_send_set_absolute_volume_cmd(Next_Label(), volume), "set the volume");
}

void Radio::SetSound(bool on) {
    Check(esp_a2d_media_ctrl(on ? ESP_A2D_MEDIA_CTRL_CHECK_SRC_RDY : ESP_A2D_MEDIA_CTRL_SUSPEND),
          on ? "start the sound" : "stop the sound");
}

void Radio::Restart() {
    printf("Bluetooth hangs. Restarting\n");
    esp_restart();
}

}  // namespace

// ---- Starting ----

static bool Start_Controller() {
    esp_bt_controller_mem_release(ESP_BT_MODE_BLE);  // Which this does not use
    esp_bt_controller_config_t config = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    esp_bluedroid_config_t library = BT_BLUEDROID_INIT_CONFIG_DEFAULT();
    return Check(esp_bt_controller_init(&config), "set up the radio") &&
           Check(esp_bt_controller_enable(ESP_BT_MODE_CLASSIC_BT), "start the radio") &&
           Check(esp_bluedroid_init_with_cfg(&library), "set up Bluetooth") &&
           Check(esp_bluedroid_enable(), "start Bluetooth");
}

static bool Start_Buttons() {
    esp_avrc_psth_bit_mask_t buttons = {};
    for (const esp_avrc_pt_cmd_t button : {ESP_AVRC_PT_CMD_PLAY, ESP_AVRC_PT_CMD_PAUSE, ESP_AVRC_PT_CMD_STOP,
                                           ESP_AVRC_PT_CMD_FORWARD, ESP_AVRC_PT_CMD_BACKWARD}) {
        esp_avrc_psth_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &buttons, button);
    }
    // Before the music, or the library refuses
    return Check(esp_avrc_ct_register_callback(Controller_Event), "listen for the volume") &&
           Check(esp_avrc_ct_init(), "start the volume") &&
           Check(esp_avrc_tg_register_callback(Target_Event), "listen for buttons") &&
           Check(esp_avrc_tg_init(), "start the buttons") &&
           Check(esp_avrc_tg_set_psth_cmd_filter(ESP_AVRC_PSTH_FILTER_SUPPORTED_CMD, &buttons), "choose the buttons");
}

bool Radio_Start() {
    s_events = xQueueCreate(MOST_WAITING, sizeof(Waiting));
    if (s_events == nullptr || !Start_Controller()) {
        return false;
    }
    esp_bt_gap_set_device_name(OWN_NAME);
    esp_bt_io_cap_t asks = ESP_BT_IO_CAP_IO;  // Pairings with a code ask ESP_BT_GAP_CFM_REQ_EVT. Most have none
    esp_bt_gap_set_security_param(ESP_BT_SP_IOCAP_MODE, &asks, sizeof(asks));
    esp_bt_pin_code_t none = {};
    esp_bt_gap_set_pin(ESP_BT_PIN_TYPE_VARIABLE, 0, none);  // Ask each time, see ESP_BT_GAP_PIN_REQ_EVT
    return Check(esp_bt_gap_register_callback(Gap_Event), "listen to Bluetooth") && Start_Buttons() &&
           Check(esp_a2d_register_callback(Music_Event), "listen for headphones") &&
           Check(esp_a2d_source_init(), "start sending music") &&
           Check(esp_a2d_source_register_data_callback(Get_Sound), "give it the sound") &&
           Check(esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE, ESP_BT_NON_DISCOVERABLE), "let headphones connect");
}

void Radio_KeepOnly(const std::vector<BluetoothAddress>& paired) {
    int count = esp_bt_gap_get_bond_device_num();
    if (count <= 0) {
        return;
    }
    std::vector<BluetoothAddress> known(static_cast<size_t>(count));
    static_assert(sizeof(BluetoothAddress) == sizeof(esp_bd_addr_t), "The library fills in a list of these");
    if (!Check(esp_bt_gap_get_bond_device_list(&count, reinterpret_cast<esp_bd_addr_t*>(known.data())), "list pairings")) {
        return;
    }
    known.resize(static_cast<size_t>(count));
    for (const BluetoothAddress& address : known) {
        if (std::find(paired.begin(), paired.end(), address) == paired.end()) {
            s_radio.Forget(address);
        }
    }
}

HeadphoneRadio& Radio_Get() {
    return s_radio;
}

bool Radio_Wait(HeadphoneEvent* event, uint32_t wait_ms) {
    Waiting waiting;
    if (xQueueReceive(s_events, &waiting, pdMS_TO_TICKS(wait_ms)) != pdTRUE) {
        return false;
    }
    *event = {waiting.type, waiting.address, waiting.value, waiting.name};
    return true;
}
