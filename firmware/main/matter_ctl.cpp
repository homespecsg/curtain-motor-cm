// Matter window covering (lift, position aware) on top of the motor: open, close, stop, go to a position.
// Matter lift percent100ths: 0 = fully open, 10000 = fully closed; the motor uses 100 % = open, so values are mirrored.
// Swap direction: bit 0 of the Mode attribute (MotorDirectionReversed), kept in the setting "reversed". It swaps what open and close mean.
#include "matter_ctl.h"
extern "C" {
#include "io.h"
#include "motor.h"
#include "settings.h"
}
#include <string.h>
#include <esp_log.h>
#include <esp_matter.h>
#include <app-common/zap-generated/attributes/Accessors.h>
#include <app/clusters/window-covering-server/window-covering-server.h>
#include <app/server/Server.h>

using namespace esp_matter;
using namespace esp_matter::endpoint;
using namespace chip::app::Clusters;

static uint16_t s_ep_id;
// Target value this firmware last wrote itself: writing the attribute calls app_attribute_update_cb like a command does,
// and without this check a status report would command the motor again (found on the jalousie, 2026-11-26).
static volatile uint16_t s_pub_tgt = 0xFFFF;

static uint16_t pct_to_matter(float pct)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    return (uint16_t)((100.0f - pct) * 100.0f + 0.5f);
}

// percent open as the user sees it (after the swap) for a motor position
static float pct_of(int32_t counts)
{
    float p = cfg()->calibrated && cfg()->travel > 0 ? 100.0f * counts / cfg()->travel : 0;
    return cfg()->reversed ? 100.0f - p : p;
}

// user percent open -> motor
static const char *go(float pct) { return motor_goto_pct(cfg()->reversed ? 100.0f - pct : pct); }

namespace {
class MotorDelegate : public WindowCovering::Delegate {
public:
    CHIP_ERROR HandleMovement(WindowCovering::WindowCoveringType type) override
    {
        if (type != WindowCovering::WindowCoveringType::Lift) return CHIP_NO_ERROR;
        chip::app::DataModel::Nullable<chip::Percent100ths> target;
        if (WindowCovering::Attributes::TargetPositionLiftPercent100ths::Get(mEndpoint, target) != chip::Protocols::InteractionModel::Status::Success || target.IsNull())
            return CHIP_ERROR_READ_FAILED;
        const char *e = go(100.0f - target.Value() / 100.0f);
        out("matter: move to %.1f %%%s%s\n", 100.0f - target.Value() / 100.0f, e ? ": " : "", e ? e : "");
        return CHIP_NO_ERROR;
    }
    CHIP_ERROR HandleStopMotion() override { motor_stop("Matter"); return CHIP_NO_ERROR; }
};
MotorDelegate s_delegate;
}  // namespace

static void app_event_cb(const chip::DeviceLayer::ChipDeviceEvent *event, intptr_t arg)
{
    switch (event->Type) {
    case chip::DeviceLayer::DeviceEventType::kCommissioningComplete:
        out("matter: pairing complete\n");
        break;
    case chip::DeviceLayer::DeviceEventType::kFabricRemoved:
        if (chip::Server::GetInstance().GetFabricTable().FabricCount() == 0) {
            out("matter: last pairing removed, open for pairing again for %d s\n", cfg()->pair_window_s);
            auto &mgr = chip::Server::GetInstance().GetCommissioningWindowManager();
            if (!mgr.IsCommissioningWindowOpen())
                (void)mgr.OpenBasicCommissioningWindow(chip::System::Clock::Seconds16(cfg()->pair_window_s), chip::CommissioningWindowAdvertisement::kDnssdOnly);
        }
        break;
    default:
        break;
    }
}

static esp_err_t app_attribute_update_cb(attribute::callback_type_t type, uint16_t endpoint_id, uint32_t cluster_id, uint32_t attribute_id, esp_matter_attr_val_t *val, void *)
{
    if (type != attribute::POST_UPDATE || endpoint_id != s_ep_id || cluster_id != WindowCovering::Id) return ESP_OK;
    if (attribute_id == WindowCovering::Attributes::Mode::Id) {         // bit 0: swap open and close
        bool rev = val->val.u8 & 1;
        if (rev != cfg()->reversed) { cfg()->reversed = rev; settings_store("reversed"); out("matter: direction %s\n", rev ? "swapped" : "normal"); }   // the main loop reports the mirrored position
        return ESP_OK;
    }
    // The delegate was not reliably called on an earlier board, so motion is also driven from the target attribute.
    if (attribute_id != WindowCovering::Attributes::TargetPositionLiftPercent100ths::Id) return ESP_OK;
    if (val->type != ESP_MATTER_VAL_TYPE_NULLABLE_UINT16 || val->val.u16 == 0xFFFF) return ESP_OK;
    if (val->val.u16 == s_pub_tgt) return ESP_OK;   // our own status report, not a command
    float pct = 100.0f - val->val.u16 / 100.0f;
    const char *e = go(pct);
    out("matter: target %.1f %%%s%s\n", pct, e ? ": " : "", e ? e : "");
    return ESP_OK;
}

static esp_err_t app_identification_cb(identification::callback_type_t, uint16_t, uint8_t, uint8_t, void *) { return ESP_OK; }

extern "C" void matter_start(void)
{
    node::config_t node_config;
    node_t *node = node::create(&node_config, app_attribute_update_cb, app_identification_cb);
    if (!node) { out("matter: could not create the node\n"); return; }
    motor_status_t st; motor_status(&st);
    window_covering::config_t wc_config;
    wc_config.window_covering.delegate = &s_delegate;
    wc_config.window_covering.mode = cfg()->reversed ? 1 : 0;
    wc_config.window_covering.feature_flags = cluster::window_covering::feature::lift::get_id();
    endpoint_t *ep = window_covering::create(node, &wc_config, ENDPOINT_FLAG_NONE, nullptr);
    if (!ep) { out("matter: could not create the window covering\n"); return; }
    cluster_t *cl = cluster::get(ep, WindowCovering::Id);
    cluster::window_covering::feature::position_aware_lift::config_t pal;
    pal.current_position_lift_percent_100ths = nullable<uint16_t>(pct_to_matter(pct_of(st.pos)));
    pal.target_position_lift_percent_100ths = nullable<uint16_t>(pct_to_matter(pct_of(st.pos)));
    cluster::window_covering::feature::position_aware_lift::add(cl, &pal);
    s_ep_id = endpoint::get_id(ep);
    esp_err_t err = esp_matter::start(app_event_cb);
    if (err != ESP_OK) { out("matter: start failed (%d)\n", err); return; }
    out("matter: started, %s\n", matter_commissioned() ? "paired" : "not paired yet (open for pairing)");
}

extern "C" bool matter_commissioned(void) { return chip::Server::GetInstance().GetFabricTable().FabricCount() > 0; }
extern "C" void matter_factory_reset(void) { esp_matter::factory_reset(); }

// The setting "reversed" can also be changed over USB, and esp-matter keeps its own stored copy of Mode: keep bit 0 equal to the setting.
static void sync_mode(void)
{
    esp_matter_attr_val_t v = esp_matter_invalid(NULL);
    if (attribute::get_val(s_ep_id, WindowCovering::Id, WindowCovering::Attributes::Mode::Id, &v) != ESP_OK) return;
    if ((bool)(v.val.u8 & 1) == cfg()->reversed) return;
    v.val.u8 = (uint8_t)((v.val.u8 & ~1) | (cfg()->reversed ? 1 : 0));
    attribute::update(s_ep_id, WindowCovering::Id, WindowCovering::Attributes::Mode::Id, &v);
}

extern "C" void matter_publish(void)
{
    if (!s_ep_id) return;
    sync_mode();
    if (!cfg()->calibrated) return;
    motor_status_t st; motor_status(&st);
    int32_t tgt_counts = st.moving ? st.target : st.pos;
    esp_matter_attr_val_t cur = esp_matter_nullable_uint16(nullable<uint16_t>(pct_to_matter(pct_of(st.pos))));
    esp_matter_attr_val_t tgt = esp_matter_nullable_uint16(nullable<uint16_t>(pct_to_matter(pct_of(tgt_counts))));
    // OperationalStatus: bits 0-1 global, 2-3 lift. 1 = opening, 2 = closing (as the user sees it, so swapped when reversed).
    uint8_t dir = !st.moving ? 0 : ((st.target > st.pos) != cfg()->reversed ? 1 : 2);
    esp_matter_attr_val_t op = esp_matter_bitmap8((uint8_t)(dir | (dir << 2)));
    s_pub_tgt = pct_to_matter(pct_of(tgt_counts));
    attribute::update(s_ep_id, WindowCovering::Id, WindowCovering::Attributes::CurrentPositionLiftPercent100ths::Id, &cur);
    attribute::update(s_ep_id, WindowCovering::Id, WindowCovering::Attributes::TargetPositionLiftPercent100ths::Id, &tgt);
    attribute::update(s_ep_id, WindowCovering::Id, WindowCovering::Attributes::OperationalStatus::Id, &op);
}
