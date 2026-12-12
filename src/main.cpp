#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <cmath>

using namespace geode::prelude;

namespace {
    // Index 0 = player 1, index 1 = player 2
    struct Buffer {
        bool pressedInAir = false;
        bool pending = false;
        float timeLeft = 0.f;
        // Invisible trajectory: measured motion, nothing is ever drawn
        float groundY = 0.f, lastY = 0.f, vy = 0.f, ay = 0.f;
    };
    Buffer s_buffers[2];
    bool s_releasing = false;

    // Seconds until the player falls back to takeoff height, or -1 if unknown
    float predictLanding(Buffer const& b, PlayerObject* p) {
        float sign = p->m_isUpsideDown ? -1.f : 1.f;
        float h = (p->getPositionY() - b.groundY) * sign;
        float v = b.vy * sign;
        float a = b.ay * sign;
        if (a >= -0.001f) return -1.f;
        float disc = v * v - 2.f * a * h;
        if (disc < 0.f) return -1.f;
        float t = (-v - std::sqrt(disc)) / a;
        return t > 0.f ? t / 60.f : -1.f;
    }

    // Only jump-style modes; delaying release in ship/wave/etc. would break control
    bool canBuffer(PlayerObject* p) {
        return p && Mod::get()->getSettingValue<bool>("enabled") && !p->m_isShip && !p->m_isBird && !p->m_isDart && !p->m_isSwing;
    }
}

class $modify(GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        if (button == 1 && !s_releasing) {
            auto player = isPlayer1 ? m_player1 : m_player2;
            auto& buf = s_buffers[isPlayer1 ? 0 : 1];

            if (down) {
                // A new tap replaces an old buffered one
                if (buf.pending) {
                    buf.pending = false;
                    s_releasing = true;
                    GJBaseGameLayer::handleButton(false, button, isPlayer1);
                    s_releasing = false;
                }
                buf.pressedInAir = canBuffer(player) && !player->m_isOnGround;
            }
            else if (buf.pressedInAir && canBuffer(player) && !player->m_isOnGround) {
                // Keep the button held until landing or timeout
                buf.pending = true;
                buf.timeLeft = Mod::get()->getSettingValue<int64_t>("window-ms") / 1000.f;
                // Prediction can only lengthen the window, up to 400 ms
                if (Mod::get()->getSettingValue<bool>("predict")) {
                    float t = predictLanding(buf, player);
                    if (t > 0.f && t <= 0.4f) buf.timeLeft = std::max(buf.timeLeft, t + 0.03f);
                }
                return;
            }
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }
};

class $modify(PlayerObject) {
    void update(float dt) {
        auto layer = m_gameLayer;
        bool wasOnGround = m_isOnGround;
        PlayerObject::update(dt);
        if (!layer) return;

        int i = this == layer->m_player1 ? 0 : this == layer->m_player2 ? 1 : -1;
        if (i < 0 || dt <= 0.f) return;

        auto& buf = s_buffers[i];
        float y = this->getPositionY();
        float vy = (y - buf.lastY) / dt;
        if (!wasOnGround && !m_isOnGround) buf.ay = (vy - buf.vy) / dt;
        buf.vy = vy;
        buf.lastY = y;
        if (m_isOnGround) buf.groundY = y;
        if (!buf.pending) return;

        buf.timeLeft -= dt / 60.f;
        if (wasOnGround || buf.timeLeft <= 0.f || !canBuffer(this)) {
            buf.pending = false;
            s_releasing = true;
            layer->handleButton(false, 1, i == 0);
            s_releasing = false;
        }
    }

    void resetObject() {
        PlayerObject::resetObject();
        s_buffers[0] = {};
        s_buffers[1] = {};
    }
};

class ZelPopup : public geode::Popup {
    CCLabelBMFont* m_value = nullptr;

    void flower(CCPoint c, float r) {
        auto draw = CCDrawNode::create();
        for (int i = 0; i < 5; i++) {
            float a = 1.5708f + i * 1.2566f;
            draw->drawDot(c + ccp(std::cos(a), std::sin(a)) * r, r * 0.65f, {1.f, 0.55f, 0.73f, 1.f});
        }
        draw->drawDot(c, r * 0.45f, {1.f, 0.87f, 0.5f, 1.f});
        m_mainLayer->addChild(draw);
    }

    void label(char const* text, CCPoint pos, float scale) {
        auto l = CCLabelBMFont::create(text, "bigFont.fnt");
        l->setScale(scale);
        l->setColor({181, 54, 112});
        l->setPosition(pos);
        m_mainLayer->addChild(l);
    }

    void toggle(char const* key, CCPoint pos) {
        auto t = CCMenuItemExt::createTogglerWithStandardSprites(0.7f, [key](CCMenuItemToggler* t) {
            Mod::get()->setSettingValue<bool>(key, !t->isToggled());
        });
        t->toggle(Mod::get()->getSettingValue<bool>(key));
        t->setPosition(pos);
        m_buttonMenu->addChild(t);
    }

    void change(int by) {
        auto v = Mod::get()->getSettingValue<int64_t>("window-ms") + by;
        v = std::max<int64_t>(10, std::min<int64_t>(300, v));
        Mod::get()->setSettingValue<int64_t>("window-ms", v);
        m_value->setString(fmt::format("{} ms", v).c_str());
    }

    void stepButton(char const* text, CCPoint pos, int by) {
        auto spr = ButtonSprite::create(text, "bigFont.fnt", "GJ_button_03.png", 0.8f);
        spr->setScale(0.7f);
        auto b = CCMenuItemExt::createSpriteExtra(spr, [this, by](auto) { this->change(by); });
        b->setPosition(pos);
        m_buttonMenu->addChild(b);
    }

    bool init() override {
        if (!Popup::init(300.f, 200.f, "square02b_001.png")) return false;
        m_bgSprite->setColor({255, 214, 229});
        flower({32.f, 26.f}, 10.f);
        flower({268.f, 28.f}, 13.f);
        flower({270.f, 176.f}, 9.f);
        label("Zel", {150.f, 174.f}, 0.8f);
        label("Buffer on", {110.f, 135.f}, 0.5f);
        toggle("enabled", {225.f, 135.f});
        label("Prediction", {110.f, 100.f}, 0.5f);
        toggle("predict", {225.f, 100.f});
        label("Window", {150.f, 68.f}, 0.45f);
        auto v = Mod::get()->getSettingValue<int64_t>("window-ms");
        m_value = CCLabelBMFont::create(fmt::format("{} ms", v).c_str(), "bigFont.fnt");
        m_value->setScale(0.55f);
        m_value->setColor({181, 54, 112});
        m_value->setPosition({150.f, 40.f});
        m_mainLayer->addChild(m_value);
        stepButton("-", {85.f, 40.f}, -10);
        stepButton("+", {215.f, 40.f}, 10);
        return true;
    }

public:
    static ZelPopup* create() {
        auto ret = new ZelPopup();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

class $modify(ZelPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        auto spr = CCSprite::create("logo.png"_spr);
        if (!spr) return;
        spr->setScale(36.f / spr->getContentSize().width);
        auto button = CCMenuItemExt::createSpriteExtra(spr, [](auto) { ZelPopup::create()->show(); });
        auto menu = CCMenu::create();
        menu->setPosition({30.f, 30.f});
        menu->addChild(button);
        this->addChild(menu, 10);
    }
};
