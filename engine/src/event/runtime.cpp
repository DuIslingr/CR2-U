#include "event/runtime.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>

#include "audio/sounddata.hpp"

namespace cr2 {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// the script's fade colours (Cr3FadeIn's table: 1..3 as they are, anything else black)
int fadeColour(int type) { return type >= 1 && type <= 3 ? type : 0; }

} // namespace

void EventFade::start(int c, int frames, float from, float to, int h) {
    colour = c;
    alpha = from, target = to;
    step = frames > 0 ? std::abs(to - from) / float(frames) : 1.0f;
    hold = h;
}

void EventFade::update() {
    if (hold > 0) return void(--hold); // (FadeWindowMenu::Update: its hold counted down before any step)
    if (alpha < target) alpha = std::min(alpha + step, target);
    else if (alpha > target) alpha = std::max(alpha - step, target);
}

EventRuntime::EventRuntime(const MvglArchive& archive, GameState& state) : archive_(archive), state_(state) {}

bool EventRuntime::loadText(const std::string& name, TextData& into) {
    std::vector<uint8_t> d;
    return archive_.read("message\\" + lower(name) + ".dat", d) && into.parse(d);
}

void EventRuntime::bindNatives(ScriptVM& vm) {
    // WaitFrame(n): the script waits n updates (ScriptLib::WaitFrame; WaitProcessor)
    vm.setNative("", "WaitFrame", [this](NativeCall& c) {
        wait_ = std::max(1, c.integer(0, 1));
        c.suspend();
    });
    // the scene
    ScriptVM* owner = &vm;
    vm.setNative("EvtScene", "Init", [this, owner](NativeCall& c) {
        std::string err;
        if (!scene_.load(archive_, c.string(0), &err)) owner->appendError("EvtScene.Init: " + err + "\n");
        terminated_ = drawSkip_ = false;
    });
    vm.setNative("EvtScene", "Terminate", [this](NativeCall&) { terminated_ = true; });
    vm.setNative("EvtScene", "SetDrawSkip", [this](NativeCall& c) { drawSkip_ = c.boolean(0); });
    vm.setNative("EvtScene", "SetAnimator", [](NativeCall&) {}); // (loads an animation ahead)
    vm.setNative("EvtScene", "Visible", [this](NativeCall& c) {
        if (EventModel* m = scene_.model(c.string(0))) m->visible = c.boolean(1);
    });
    vm.setNative("EvtScene", "IsVisible", [this](NativeCall& c) {
        const EventModel* m = scene_.model(c.string(0));
        c.result(m && m->visible);
    });
    // ChangeAnimator(model, "e826", loop): the model plays <figure>e826 from its start
    vm.setNative("EvtScene", "ChangeAnimator", [this](NativeCall& c) {
        if (EventModel* m = scene_.model(c.string(0))) {
            // (EvtMotionManager::SetMotion's direct path - blend -1 - binds it in slot 1 but leaves a
            // running blend's state, its count zeroed: the next Update ends that blend, setting the
            // held motion to the blend's target, now none, and slot 1 to nothing (asm 0x3a300c) -
            // the model back on its own animation. In the blend's own update, before its first
            // Update, the motion is bound but never stepped: `held`)
            const bool running = m->blendSeconds > 0 && m->animTime > 0 && m->animTime <= m->blendSeconds + 1e-4f;
            const bool pending = m->blendSeconds > 0 && m->animTime <= 0;
            if (running) {
                m->animation.clear(), m->loop = true, m->held = false;
            } else {
                m->animation = m->figure + c.string(1);
                m->loop = c.boolean(2, true);
                if (pending) m->held = true;
            }
            m->animTime = 0;
            m->blendSeconds = 0;
        }
    });
    // ChangeAnimatorBlend(model, "e007", loop, updates): the same, faded in from the motion before
    // over that many updates (the scripts' ModelAnim passes 3.0, 8.0, 10.0 for its motions: 0.15,
    // 0.4, 0.5 s. EvtModel::SetEventAnimDirect hands EvtMotionManager::SetMotion the value * 0.05,
    // which counts it / 0.05 updates (truncated) - the value itself; ChangeAnimator passes -1: none.
    // Read as seconds, every cutscene's motions faded in 20 times too slowly: a run started with
    // its SetMove slid across in the pose before, and a ChangeAnimator a second later still landed
    // inside the blend - the model on its own animation, the bind pose's arms out: #12)
    vm.setNative("EvtScene", "ChangeAnimatorBlend", [this](NativeCall& c) {
        if (EventModel* m = scene_.model(c.string(0))) {
            // (EvtMotionManager::SetMotion blends only from a motion it already holds, +0x24 - none
            // till a first ChangeAnimator(Blend): the figure's own animation is switched from at once)
            m->blendFrom = m->animation;
            m->blendFromTime = m->held ? 0.0f : m->animTime;
            const float value = std::max(c.number(3), 0.0f);
            const int updates = int(value * 0.05f / 0.05f); // (+0x14: vcvt.s32 truncates)
            m->blendSeconds = m->animation.empty() ? 0.0f : float(updates) * kTick;
            m->animation = m->figure + c.string(1);
            m->loop = c.boolean(2, true);
            m->animTime = 0;
        }
    });
    // PlayEffect / PlayEffectLoop (Cr3EvtScenePlayEffect): shown, its own animation from the start,
    // once or looping
    auto effect = [this](NativeCall& c, bool loop) {
        if (EventModel* m = scene_.model(c.string(0))) m->visible = true, m->animTime = 0, m->loop = loop, m->blendSeconds = 0;
    };
    vm.setNative("EvtScene", "PlayEffect", [effect](NativeCall& c) { effect(c, false); });
    vm.setNative("EvtScene", "PlayEffectLoop", [effect](NativeCall& c) { effect(c, true); });
    // ChangeAlpha(model, from, to, frames) (Cr3EvtSceneSetAlpha); SetPosDirect(model, x, y, z) /
    // SetPosLocator(model, other) (Cr3EvtSceneSetEvtModelPosition*: an effect where another model is)
    vm.setNative("EvtScene", "ChangeAlpha", [this](NativeCall& c) {
        if (EventModel* m = scene_.model(c.string(0)))
            m->alphaFrom = c.number(1), m->alphaTo = c.number(2), m->alphaSeconds = float(std::max(c.integer(3), 0)) * kTick, m->alphaTime = 0;
    });
    vm.setNative("EvtScene", "SetPosDirect", [this](NativeCall& c) { scene_.pin(c.string(0), c.number(1), c.number(2), c.number(3)); });
    // (a vista's Cr3FieldMapCharacter.ChangeModel: no field player then - FldUtilGetFieldMapPlayerInstance
    // none - so nothing; the field's own binding, made after these, changes its leader)
    vm.setNative("Cr3FieldMapCharacter", "ChangeModel", [](NativeCall&) {});
    vm.setNative("EvtScene", "Move", [this](NativeCall& c) { scene_.slide(c.string(0), c.integer(1), c.integer(2)); });
    vm.setNative("EvtScene", "ChangeModelColor", [this](NativeCall& c) {
        if (EventModel* m = scene_.model(c.string(0))) m->color = std::clamp(c.integer(1), -1, 3);
    });
    vm.setNative("EvtScene", "ShadowVisible", [this](NativeCall& c) {
        if (EventModel* m = scene_.model(c.string(0))) m->shadow = c.boolean(1);
    });
    vm.setNative("EvtScene", "IsShadowVisible", [this](NativeCall& c) {
        const EventModel* m = scene_.model(c.string(0));
        c.result(m && m->hasShadow() && m->shadow);
    });
    vm.setNative("EvtScene", "ChangeDirection", [this](NativeCall& c) { scene_.turnTo(c.string(0), c.string(1), c.integer(2)); });
    vm.setNative("EvtScene", "SetPosLocator", [this](NativeCall& c) { scene_.pinTo(c.string(0), c.string(1)); });
    vm.setNative("VistaEvent", "CameraQuake", [this](NativeCall& c) { scene_.quake(c.number(0), c.number(1), c.number(2), c.integer(3)); });
    vm.setNative("VistaEvent", "CameraQuakeStop", [this](NativeCall&) { scene_.quakeStop(); });
    // the light colours: DirectionalLightColorAnimStart(from intensity, to intensity, from colour,
    // to colour, frames) / DirectStart(intensity, colour) / DirectStop; the hemisphere's (sky from,
    // sky to, ground from, ground to, frames) / DirectStart(sky, ground) / DirectStop
    auto vec = [](NativeCall& c, int i, float* out, int n) {
        static const char* const kNames[4] = {"x", "y", "z", "w"};
        for (int k = 0; k < n; ++k) out[k] = c.member(i, kNames[k]);
    };
    vm.setNative("VistaEvent", "DirectionalLightColorAnimStart", [this, vec](NativeCall& c) {
        EventScene::LightColour& l = scene_.directional();
        vec(c, 2, l.from, 3), vec(c, 3, l.to, 3);
        l.from[3] = c.number(0), l.to[3] = c.number(1);
        l.anim = true, l.frame = 0, l.frames = std::max(c.integer(4), 1);
        std::copy(l.from, l.from + 4, l.now);
    });
    vm.setNative("VistaEvent", "DirectionalLightColorDirectStart", [this, vec](NativeCall& c) {
        EventScene::LightColour& l = scene_.directional();
        vec(c, 1, l.held, 3);
        l.held[3] = c.number(0), l.direct = true;
    });
    vm.setNative("VistaEvent", "DirectionalLightColorDirectStop", [this](NativeCall&) { scene_.directional().direct = false; });
    vm.setNative("VistaEvent", "HemisphereLightColorAnimStart", [this, vec](NativeCall& c) {
        EventScene::LightColour& l = scene_.hemisphere();
        vec(c, 0, l.from, 3), vec(c, 1, l.to, 3), vec(c, 2, l.groundFrom, 3), vec(c, 3, l.groundTo, 3);
        l.anim = true, l.frame = 0, l.frames = std::max(c.integer(4), 1);
        std::copy(l.from, l.from + 3, l.now), std::copy(l.groundFrom, l.groundFrom + 3, l.ground);
    });
    vm.setNative("VistaEvent", "HemisphereLightColorDirectStart", [this, vec](NativeCall& c) {
        EventScene::LightColour& l = scene_.hemisphere();
        vec(c, 0, l.held, 3), vec(c, 1, l.heldGround, 3);
        l.direct = true;
    });
    vm.setNative("VistaEvent", "HemisphereLightColorDirectStop", [this](NativeCall&) { scene_.hemisphere().direct = false; });
    // SetMapAnimPause(on): the vista map's own animation held (VistaMain +0x28)
    vm.setNative("VistaEvent", "SetMapAnimPause", [this](NativeCall& c) { mapAnimPaused = c.boolean(0); });
    vm.setNative("EvtScene", "SetFaceTexture", [this](NativeCall& c) { faces_[c.integer(0)] = c.string(1); });
    vm.setNative("EvtScene", "ChangeModelFace", [this](NativeCall& c) {
        if (EventModel* m = scene_.model(c.string(0))) m->face = c.integer(1, -1);
    });
    // the vista's timelines (in the scene's frames)
    vm.setNative("VistaEvent", "SetMove", [this](NativeCall& c) { scene_.setMove(c.string(0), c.number(1), c.number(2)); });
    vm.setNative("VistaEvent", "CameraMove", [this](NativeCall& c) { scene_.cameraMove(c.number(0), c.number(1)); });
    vm.setNative("VistaEvent", "LightMove", [this](NativeCall& c) { scene_.lightMove(c.number(0), c.number(1)); });
    // the player's slash (WaitPlayerSlash: ExecutionStart, then CheckExecution each frame until
    // the swipe; ExecutionEndStart the finishing one)
    vm.setNative("VistaEvent", "ExecutionStart", [this](NativeCall&) { execution_ = true, executionEnd_ = false, pageTime_ = 0; });
    vm.setNative("VistaEvent", "ExecutionEndStart", [this](NativeCall&) { execution_ = true, executionEnd_ = true, pageTime_ = 0; });
    vm.setNative("VistaEvent", "CheckExecution", [this](NativeCall& c) { c.result(!execution_); });
    // the message window
    auto textData = [this](NativeCall& c) { loadText(c.string(0), text_); };
    auto nameData = [this](NativeCall& c) { loadText(c.string(0), names_); };
    vm.setNative("EvtWindow", "LoadSharedTextData", textData);
    vm.setNative("EvtWindow", "UnloadSharedData", [this](NativeCall&) { text_ = TextData(); });
    // Cr3Touch.GetTouchState (Cr3UtilGetTouchState: the first finger's event bits): 1 once after a
    // tap - and, pages turning by themselves, once a call has gone on autoPage's seconds - else 0
    vm.setNative("Cr3Touch", "GetTouchState", [this](NativeCall& c) {
        if (!touched_ && autoPage > 0 && (touchWait_ += kTick) >= autoPage) touched_ = true;
        c.result(touched_ ? 1 : 0);
        if (touched_) touched_ = false, touchWait_ = 0;
    });
    vm.setNative("VistaEvent", "GetMapAnimPause", [this](NativeCall& c) { c.result(mapAnimPaused); });
    // (LoadMessageData(name), or (window, name): the tutorials' AnnounceTutorialTxt for 3 / 4)
    vm.setNative("EvtWindow", "LoadMessageData", [this](NativeCall& c) {
        if (!c.string(0).empty() || c.count() < 2) loadText(c.string(0), text_);
        else loadText(c.string(1), windowText_[c.integer(0)]);
    });
    vm.setNative("EvtWindow", "UnloadData", [this](NativeCall& c) { windowText_.erase(c.integer(0, -1)); });
    // the tutorials' pictures (TutorialPicture)
    auto pictureAdd = [this](NativeCall& c) {
        if (tutorialPicture_.images.size() < 5) tutorialPicture_.images.push_back(c.string(0));
    };
    auto pictureShow = [this](NativeCall& c) { tutorialPicture_.shown = c.integer(0, -1); };
    vm.setNative("Cr3FieldTutorial", "Create", [this](NativeCall&) { tutorialPicture_ = TutorialPicture(); });
    vm.setNative("Cr3FieldTutorial", "Delete", [this](NativeCall&) { tutorialPicture_ = TutorialPicture(); });
    vm.setNative("Cr3FieldTutorial", "LoadTexture", pictureAdd);
    vm.setNative("Cr3FieldTutorial", "SetTexture", pictureShow);
    vm.setNative("Cr3FieldTutorial", "Visible", [this](NativeCall& c) { tutorialPicture_.visible = c.boolean(0); });
    vm.setNative("InterfaceWindow", "GetTutorialID", [this](NativeCall& c) { c.result(tutorialId); });
    vm.setNative("InterfaceWindow", "SetTutorialTexture", pictureAdd);
    vm.setNative("InterfaceWindow", "SetTutorialTextureNumber", pictureShow);
    vm.setNative("InterfaceWindow", "VisibleTutorialTexture", [this](NativeCall&) { tutorialPicture_.visible = true; });
    vm.setNative("InterfaceWindow", "UnVisibleTutorialTexture", [this](NativeCall&) { tutorialPicture_.visible = false; });
    vm.setNative("EvtWindow", "LoadSharedNameData", nameData);
    vm.setNative("EvtWindow", "LoadNameData", nameData);
    // (a window argument of null: the vista's, Cr3Work 2's usual value)
    vm.setNative("EvtWindow", "Open", [this](NativeCall& c) {
        const int w = c.integer(0, Vista);
        if (openWindows_.insert(w).second) opened_[w] = -kTick, closing_.erase(w); // (the menu made now, stepped from the next update)
        skipOff_.erase(w), pageSendOff_.erase(w); // (EvtWindow::Open: the skip and wait buttons allowed again)
    });
    auto close = [this](int w) {
        if (openWindows_.erase(w)) opened_.erase(w), closing_[w] = -kTick; // (EndStringDisplay: the out animation set, stepped from the next update)
        if (w == messageWindow_) message_ = 0, endHold_ = 0;
    };
    vm.setNative("EvtWindow", "Close", [close](NativeCall& c) { close(c.integer(0, Vista)); });
    vm.setNative("EvtWindow", "UnloadAll", [this](NativeCall&) { openWindows_.clear(), opened_.clear(), closing_.clear(), message_ = 0, endHold_ = 0; });
    // the cut-ins' portraits
    vm.setNative("EvtFace", "SetTexture", [this](NativeCall& c) { cutInImages_.push_back({c.integer(1), c.string(0)}); });
    vm.setNative("EvtFace", "DeleteTexture", [this](NativeCall&) { cutInImages_.clear(); });
    // (CutInWindowMenu: made with its layout's io animation playing from 0 - stepped from the next
    // update -; EndCutInWindow turns it back from where it is, gone at 0)
    vm.setNative("EvtFace", "Create", [this](NativeCall& c) {
        const int k = c.integer(0, -1);
        if (k >= 0 && k < kCutIns) cutIns_[size_t(k)] = Portrait{true, false, 0, -1, 1, true};
    });
    auto endCutIn = [this](int n) {
        static const int kEnd[6] = {0, 1, 2, -1, 3, 4}; // (EndCutInWindow: 3 every one)
        if (n < 0 || n > 5) return;
        for (int k = 0; k < kCutIns; ++k)
            if ((n == 3 || kEnd[n] == k) && cutIns_[size_t(k)].open && !cutIns_[size_t(k)].closing) cutIns_[size_t(k)].closing = cutIns_[size_t(k)].fresh = true;
    };
    vm.setNative("EvtFace", "Delete", [endCutIn](NativeCall& c) { endCutIn(c.integer(0, -1)); });
    vm.setNative("EvtFace", "DispOff", [endCutIn](NativeCall&) { endCutIn(3); });
    vm.setNative("EvtFace", "ChangeTexture", [this](NativeCall& c) {
        const int k = c.integer(0, -1), id = c.integer(1, -1);
        if (k >= 0 && k < kCutIns && !cutInImage(id).empty()) cutIns_[size_t(k)].texture = id;
    });
    vm.setNative("EvtFace", "SetColor", [this](NativeCall& c) {
        const int k = c.integer(0, -1);
        if (k >= 0 && k < kCutIns) cutIns_[size_t(k)].bright = c.number(1, 1);
    });
    vm.setNative("EvtWindow", "SetMessage", [this](NativeCall& c) {
        messageWindow_ = c.integer(0, Vista);
        message_ = c.integer(1);
        const auto own = windowText_.find(messageWindow_);
        const TextData& td = own != windowText_.end() ? own->second : text_;
        parsed_ = parseMessage(td.message(message_, language), linesOf(messageWindow_));
        page_ = 0, pageTime_ = 0, revealed_ = 0, stop_ = 0, stopTime_ = 0, ended_ = false, endHold_ = 0; // (a new message: the last one's end no longer pending)
        // (its voice - the text's trailer: EvtWindow::ShowMessage's PlayVoice, the last one stopped -
        // unless IsSkip, the window's fast-forward or the skip button held: then none)
        const bool skipping = (fastForward && fastForwardShown()) || skipHeld(); // (\m turns the window's off, not EvtSkip's)
        if (const int v = td.voice(message_); v >= 0 && soundHooks().playVoice && !skipping) {
            if (soundHooks().stopAllVoices) soundHooks().stopAllVoices(0);
            soundHooks().playVoice(v);
        }
        pageStarted();
        if (parsed_.pages.empty()) message_ = 0;
        else ++messagesSet_;
    });
    // SetMessageText(window, text): the text itself as the message (EvtWindow::SetMessage(char*))
    vm.setNative("EvtWindow", "SetMessageText", [this](NativeCall& c) {
        messageWindow_ = c.integer(0, Vista), message_ = 0x7fff;
        parsed_ = parseMessage(c.string(1), linesOf(messageWindow_));
        page_ = 0, pageTime_ = 0, revealed_ = 0, stop_ = 0, stopTime_ = 0, ended_ = false, endHold_ = 0;
        pageStarted();
        if (parsed_.pages.empty()) message_ = 0;
        else ++messagesSet_;
    });
    // SetWaitButtonEnable(window, on) (PermitPageSend): off, a tap or the page time doesn't turn the
    // page - the script ends it (each Open allows it again)
    vm.setNative("EvtWindow", "SetWaitButtonEnable", [this](NativeCall& c) {
        if (c.boolean(1)) pageSendOff_.erase(c.integer(0, Vista));
        else pageSendOff_.insert(c.integer(0, Vista));
    });
    // SetItemMessage(window, item): announce 0x75 ("... %s ...") with the item's name (EvtWindow::SetItemMessage)
    vm.setNative("EvtWindow", "SetItemMessage", [this](NativeCall& c) {
        const int w = c.integer(0, 7), id = c.integer(1, 0);
        if (id <= 0) return;
        if (itemNames_.count() == 0) loadText("ItemName", itemNames_);
        const auto own = windowText_.find(w);
        TextData announce;
        if (own == windowText_.end()) loadText("AnnounceBattle", announce);
        std::string t = (own != windowText_.end() ? own->second : announce).message(0x75, language);
        if (const size_t p = t.find("%s"); p != std::string::npos) t.replace(p, 2, itemNames_.message(id, language));
        messageWindow_ = w, message_ = 0x75, itemShown_ = id;
        parsed_ = parseMessage(t, linesOf(w));
        page_ = 0, pageTime_ = 0, revealed_ = 0, stop_ = 0, stopTime_ = 0, ended_ = false, endHold_ = 0;
        pageStarted();
        if (parsed_.pages.empty()) message_ = 0;
        else ++messagesSet_;
    });
    vm.setNative("EvtWindow", "CheckMessage", [this](NativeCall& c) { c.result(message_ == 0 || ended_); });
    vm.setNative("EvtWindow", "ShowYesNoButton", [this](NativeCall&) { yesNoShown_ = true, yesNo_ = 0, yesNoAge_ = 0, yesNoClosing_ = -1; });
    vm.setNative("EvtWindow", "HideYesNoButton", [this](NativeCall&) {
        if (yesNoShown_) yesNoClosing_ = -kTick; // (its first step the update after, as the windows')
        yesNoShown_ = false;
    });
    vm.setNative("EvtWindow", "CheckYesNoButton", [this](NativeCall& c) {
        if (askYesNo) c.result(yesNo_);
    });
    // SkipMessage: the page shown whole at once (EvtWindowMessage::SkipMessage - InterfaceMain::
    // SkipMessageWindowStringDisplay: its typing skipped; the message stays till a tap or Close)
    vm.setNative("EvtWindow", "SetSkipButtonEnable", [this](NativeCall& c) {
        if (c.boolean(1)) skipOff_.erase(c.integer(0, Vista));
        else skipOff_.insert(c.integer(0, Vista));
    });
    vm.setNative("EvtWindow", "SkipMessage", [this](NativeCall&) { if (message_ > 0) showWhole(); });
    // the fades: (type, frames), the 2s (type, frames, from %, to %). InterfaceMain's fade windows
    // (FadeWindowMenu) move in InterfaceMain::Update, which GameMain::Update runs before the
    // scripts: a fade out's (SetFadeOut -> InterfaceOpenAnimeSet) first step is the update after the
    // call; a fade in's (SetFadeIn -> InterfaceCloseAnimeSet) holds three updates more first (its
    // +0x18 = 3, counted down by FadeWindowMenu::Update before any step), so the screen starts
    // clearing at the fourth update. Cr3Fade's own count - what a vista's end waits for - runs from
    // the call, without the hold.
    static constexpr int kFadeOutHold = 1, kFadeInHold = 4;
    vm.setNative("Cr3Fade", "FadeIn", [this](NativeCall& c) { fade_.start(fadeColour(c.integer(0)), c.integer(1), 1, 0, kFadeInHold); });
    vm.setNative("Cr3Fade", "FadeOut", [this](NativeCall& c) { fade_.start(fadeColour(c.integer(0)), c.integer(1), 0, 1, kFadeOutHold); });
    auto fade2 = [this](NativeCall& c, int hold) {
        fade_.start(fadeColour(c.integer(0)), c.integer(1), c.number(2) / 100.0f, c.number(3) / 100.0f, hold);
    };
    vm.setNative("Cr3Fade", "SetEffectLine", [this](NativeCall&) { effectLine = true; });
    vm.setNative("Cr3Fade", "DeleteEffectLine", [this](NativeCall&) { effectLine = false; });
    vm.setNative("Cr3Fade", "FadeIn2", [fade2](NativeCall& c) { fade2(c, kFadeInHold); });
    vm.setNative("Cr3Fade", "FadeOut2", [fade2](NativeCall& c) { fade2(c, kFadeOutHold); });
    // the vista's skip button (EvtSkip): held - the viewer's fastForward while it shows
    vm.setNative("EvtSkip", "CheckButtonTouch", [this](NativeCall& c) { c.result(skipHeld()); });
    vm.setNative("EvtSkip", "ButtonCreate", [this](NativeCall&) { skipButton_ = true; });
    vm.setNative("EvtSkip", "ButtonDelete", [this](NativeCall&) { skipButton_ = false; });
    vm.setNative("EvtSkip", "ButtonSetVisible", [this](NativeCall& c) { skipButton_ = c.boolean(0); });
    // the sound (Cr3Sound -> Cr3UtilSound*: soundHooks, the player's; none set - silence, GetState
    // -2): PlayBGM(track, fade frames), StopBGM(frames), ReleaseBGM, GetState(0 the music, 1 the
    // effects), PlaySE(clip) / PlaySE_Repeat(clip: looping, its slot), StopSE(slot, frames),
    // StopSEAll(frames), PlayVoice(clip), StopVoiceAll(frames)
    vm.setNative("Cr3Sound", "PlayBGM", [](NativeCall& c) {
        if (soundHooks().playBgm) soundHooks().playBgm(c.integer(0), c.integer(1));
    });
    vm.setNative("Cr3Sound", "StopBGM", [](NativeCall& c) {
        if (soundHooks().stopBgm) soundHooks().stopBgm(c.integer(0));
    });
    vm.setNative("Cr3Sound", "ReleaseBGM", [](NativeCall&) {
        if (soundHooks().releaseBgm) soundHooks().releaseBgm();
    });
    vm.setNative("Cr3Sound", "GetState", [](NativeCall& c) { c.result(soundHooks().state ? soundHooks().state(c.integer(0)) : -2); });
    vm.setNative("Cr3Sound", "PlaySE", [](NativeCall& c) { c.result(soundHooks().playSe ? soundHooks().playSe(c.integer(0), false) : -1); });
    vm.setNative("Cr3Sound", "PlaySE_Repeat", [](NativeCall& c) { c.result(soundHooks().playSe ? soundHooks().playSe(c.integer(0), true) : -1); });
    vm.setNative("Cr3Sound", "StopSE", [](NativeCall& c) {
        if (soundHooks().stopSe) soundHooks().stopSe(c.integer(0, -1), c.integer(1));
    });
    vm.setNative("Cr3Sound", "StopSEAll", [](NativeCall& c) {
        if (soundHooks().stopAllSe) soundHooks().stopAllSe(c.integer(0));
    });
    vm.setNative("Cr3Sound", "PlayVoice", [](NativeCall& c) {
        if (soundHooks().stopAllVoices) soundHooks().stopAllVoices(0);
        c.result(soundHooks().playVoice ? soundHooks().playVoice(c.integer(0)) : -1);
    });
    vm.setNative("Cr3Sound", "StopVoiceAll", [](NativeCall& c) {
        if (soundHooks().stopAllVoices) soundHooks().stopAllVoices(c.integer(0));
    });
}

void EventRuntime::fadeOut(int colour, int frames) {
    fade_.start(fadeColour(colour), frames, 0, 1, 1); // (as Cr3Fade.FadeOut: its first step the update after)
}

void EventRuntime::reset() {
    // Reusing a runtime for another room must act like fresh vista/window objects.
    // Keep the host's playback policy, language and manual selection, but no old input/UI.
    mapAnimPaused = effectLine = fastForward = false;
    skipButton_ = touched_ = false;
    touchWait_ = yesNoAge_ = 0, yesNoClosing_ = -1;
    skipOff_.clear(), pageSendOff_.clear();
    itemShown_ = messagesSet_ = 0;
    parsed_ = ParsedMessage();
    executionEnd_ = false;
    error_.clear();
    scene_ = EventScene();
    fade_ = EventFade();
    faces_.clear();
    text_ = TextData(), names_ = TextData();
    windowText_.clear(), tutorialPicture_ = TutorialPicture();
    openWindows_.clear(), opened_.clear(), closing_.clear();
    yesNoShown_ = false, yesNo_ = 0;
    cutIns_ = {}, cutInImages_.clear();
    messageWindow_ = Vista, message_ = page_ = revealed_ = 0, pageTime_ = stopTime_ = 0, stop_ = 0, ended_ = false;
    endHold_ = 0, blockTime_ = 0;
    execution_ = false;
    terminated_ = drawSkip_ = false;
    wait_ = frame_ = 0;
}

bool EventRuntime::start(const std::string& function) { return start(function, function); }

bool EventRuntime::start(const std::string& name, const std::string& function) {
    error_.clear();
    reset();
    state_.next.battle = -1;
    vm_ = std::make_unique<ScriptVM>();
    bindGameState(*vm_, state_);
    bindNatives(*vm_);
    std::vector<uint8_t> bytecode;
    const std::string script = "script\\" + lower(name) + ".nut";
    if (!archive_.read(script, bytecode, &error_) || !vm_->load(bytecode, script) || !vm_->runMain()) {
        if (error_.empty()) error_ = script + ": " + vm_->error();
        return false;
    }
    const std::string fn = vm_->findFunction(function);
    if (fn.empty()) return error_ = script + ": no function " + function, false;
    if (!vm_->call(fn)) return error_ = fn + ": " + vm_->error(), false;
    return true;
}

bool EventRuntime::running() const { return vm_ && vm_->waiting(); }

bool EventRuntime::tick() { return update(vm_.get()); }

bool EventRuntime::update(ScriptVM* vm) {
    ++frame_;
    scene_.update(kTick);
    if (vm && vm->waiting() && --wait_ <= 0) {
        wait_ = 0;
        if (!vm->resume()) return error_ = vm->error(), false;
    }
    // (the last page's tap: EvtWindow::UpdatePage turns its last block in the update that reads the
    // tap, the next update's UpdatePage sees the page's end and EvtWindow::Update ends the message
    // - after the script's turn, so its CheckMessage says so the update after that)
    if (endHold_ > 0 && --endHold_ == 0) {
        message_ = 0, page_ = 0;
        if (soundHooks().stopAllVoices) soundHooks().stopAllVoices(0);
    }
    if (message_ > 0) blockTime_ += kTick;
    // (the window's menu, until its in animation has played, neither steps nor draws its texts, nor
    // says them typed - EvtWindow::UpdatePage's stops and taps wait on that; the first character
    // is made all the same, SetStringData's step)
    const bool up = messageWindowUp();
    if (message_ > 0 && !up) {
        if (revealed_ == 0 && !typed()) ++revealed_;
    } else if (!pageNoSkip() && ((fastForward && fastForwardShown()) || (skipHeld() && message_ > 0))) { // (a button held: the page whole, then the next at once - EvtWindow::IsSkip)
        // (EvtWindow::UpdatePage: the skip passes the typing and the tap marks, not a \w's wait -
        // that counts its frames once its block is shown, whatever IsSkip says)
        static const TextPage kNone;
        const TextPage& pg = message_ > 0 && page_ < int(parsed_.pages.size()) ? parsed_.pages[size_t(page_)] : kNone;
        while (stop_ < pg.stops.size() && pg.stops[stop_].wait == 0) ++stop_;
        if (typed()) advance(false);
        else if (stop_ < pg.stops.size()) {
            revealed_ = std::max(revealed_, pg.stops[stop_].at);
            if ((stopTime_ += kTick) * 20 >= float(pg.stops[stop_].wait)) ++stop_, stopTime_ = 0, blockTime_ = 0;
        } else showWhole();
    } else if (message_ > 0 && !typed()) { // (a character an update; the page's time counts once it's typed)
        if (const TextStop* s = held(); !s) {
            ++revealed_;
            // (\*: EvtWindow::CheckMessage wants the page's end, the text typed - CheckDisplayEnd in
            // the update of its last character - and the text's end past it: the script's next
            // CheckMessage says so; the page stays shown till the next message or Close)
            if (ending()) ended_ = true;
        } else if (s->wait > 0 && (stopTime_ += kTick) * 20 >= float(s->wait)) ++stop_, stopTime_ = 0, blockTime_ = 0;
        else if (s->wait == 0 && autoPage > 0 && (pageTime_ += kTick) >= autoPage) advance(false); // (a tap mark: as a page)
    } else if (message_ > 0 && ending()) ended_ = true; // (\*: its end by itself - the script's CheckMessage, the page still shown till the next or Close: EvtWindow::UpdatePage / Update)
    else if ((message_ > 0 || execution_) && autoPage > 0 && (pageTime_ += kTick) >= autoPage) advance(false);
    fade_.update();
    if (yesNoShown_ && (yesNoAge_ += kTick) >= autoPage && autoPage > 0 && askYesNo && !yesNo_) yesNo_ = 1; // (pages by themselves: yes)
    if (!yesNoShown_ && yesNoClosing_ >= -kTick && (yesNoClosing_ += kTick) > 1.0f) yesNoClosing_ = -1; // (choice_io back: 0.2 s)
    for (auto& [w, t] : opened_) t += kTick;
    for (auto it = closing_.begin(); it != closing_.end();) // (out animations: a second at most)
        it = (it->second += kTick) > 1.0f ? closing_.erase(it) : std::next(it);
    for (Portrait& c : cutIns_) {
        if (!c.open) continue;
        if (c.fresh) c.fresh = false; // (the update of the Create / Delete: no step yet)
        else if (!c.closing) c.time = std::min(c.time + kTick, kCutInSeconds);
        else if ((c.time -= kTick) <= 0) c = Portrait(); // (back to its start: gone)
    }
    return true;
}

float EventRuntime::openSeconds(int w) {
    switch (w) {
    case CutIn: return 0.15f;                            // msgWin_in
    case AnnounceA: case AnnounceB: case Tutorial: return 0.2f; // annoWin_in / helpWin_in
    case System: return 0.15f;                           // sysWin_io
    case 7: return 0.2f;                                 // getItem_in
    default: return kTick;                               // (the vista's vstWin_io and the narration's: no length - the one update of the menu's first step)
    }
}

bool EventRuntime::messageWindowUp() const {
    const auto it = opened_.find(messageWindow_);
    return it == opened_.end() || it->second + 1e-4f >= openSeconds(messageWindow_); // (never opened: as up - checks, SetMessage without an Open)
}

float EventRuntime::windowAge(int w) const {
    if (auto it = opened_.find(w); it != opened_.end()) return it->second;
    if (auto it = closing_.find(w); it != closing_.end()) return it->second;
    return -1;
}

std::string EventRuntime::cutInImage(int id) const {
    for (const auto& [i, image] : cutInImages_)
        if (i == id) return image;
    return {};
}

void EventRuntime::advance(bool tap, bool onWindow) {
    pageTime_ = 0;
    if (execution_) {
        execution_ = false;
        return;
    }
    if (message_ <= 0 || ended_ || endHold_ > 0) return;
    if (tap && !messageWindowUp()) return; // (the menu's TouchGestureTap: nothing till its animation has ended; UpdatePage: not typed)
    // (EvtWindow::UpdatePage: a stop's taps are read once its timer - from the block's start, reset by
    // EvtWindowPage::NextBlock - has passed 0.15 s; a button held reads them at once)
    const bool early = tap && blockTime_ + 1e-4f < 0.15f;
    if (!typed()) {
        const std::vector<TextStop>& stops = parsed_.pages[size_t(page_)].stops;
        if (const TextStop* s = held()) { // (at a tap mark: the page's next part; a timed one reads no tap)
            if (s->wait == 0 && !early) ++stop_, blockTime_ = 0;
            return;
        }
        // (else NarrationWindowMenu::TouchGestureTap - its +0x49 set at the window's open,
        // SetNarrationWindow's parameter 0xf -: MenuText::SetSkipFlag on the block's lines, shown
        // whole up to its next stop; a timed one then waits its frames. The cut-ins' window takes
        // that tap on its own tap area alone - ConversationWindowMenu::TouchGestureTap's
        // Cr3UtilCheckHitTapCollision; the vista's and the narration's anywhere)
        if (tap && messageWindow_ == CutIn && !onWindow) return;
        if (stop_ < stops.size()) revealed_ = std::max(revealed_, stops[stop_].at), stopTime_ = 0;
        else showWhole();
        return;
    }
    if (ending()) { // (\*: skipped by the reader)
        if (soundHooks().stopAllVoices) soundHooks().stopAllVoices(0);
        ended_ = true;
        return;
    }
    if (pageSendOff_.count(messageWindow_)) return; // (SetWaitButtonEnable false: the script's to end)
    if (early) return;
    if (page_ + 1 >= int(parsed_.pages.size())) { // (the last page: shown two updates more, then gone)
        endHold_ = 2;
        return;
    }
    revealed_ = 0, stop_ = 0, stopTime_ = 0;
    ++page_;
    pageStarted();
}

// a page begun (SetMessage's first, a tap's next): its block's timer from now
void EventRuntime::pageStarted() { blockTime_ = 0; }

bool EventRuntime::typed() const {
    if (message_ <= 0 || page_ >= int(parsed_.pages.size())) return true;
    const TextPage& p = parsed_.pages[size_t(page_)];
    int n = 0;
    for (const TextLine& l : p.lines)
        for (unsigned char c : l.text) n += (c & 0xc0) != 0x80; // (code points)
    return revealed_ >= n && stop_ >= p.stops.size();
}

// (EvtWindow::GetLinePerPage: the cut-in, announcements, tutorial and system windows 3, the vista's 2,
// the item's 1, the narration's 10)
int EventRuntime::linesOf(int window) {
    switch (window) {
    case Vista: return 2;
    case Narration: return 10;
    case 7: return 1;
    default: return window >= CutIn && window <= System ? 3 : 0;
    }
}
bool EventRuntime::pageNoSkip() const {
    return message_ > 0 && page_ < int(parsed_.pages.size()) && parsed_.pages[size_t(page_)].noSkip;
}

void EventRuntime::showWhole() {
    revealed_ = 1 << 20, stopTime_ = 0;
    if (message_ > 0 && page_ < int(parsed_.pages.size())) stop_ = parsed_.pages[size_t(page_)].stops.size();
}

bool EventRuntime::ending() const { return parsed_.ends && page_ + 1 >= int(parsed_.pages.size()) && typed(); }

const TextStop* EventRuntime::held() const {
    if (message_ <= 0 || page_ >= int(parsed_.pages.size())) return nullptr;
    const std::vector<TextStop>& stops = parsed_.pages[size_t(page_)].stops;
    return stop_ < stops.size() && revealed_ >= stops[stop_].at ? &stops[stop_] : nullptr;
}

bool EventRuntime::awaitingTap() const {
    const TextStop* s = held();
    return (typed() && !ending()) || (s && s->wait == 0);
}

std::string EventRuntime::speakerName() const {
    if (parsed_.speaker < 0) return {};
    const ParsedMessage n = parseMessage(names_.message(parsed_.speaker + 1, language));
    return n.pages.empty() || n.pages[0].lines.empty() ? std::string() : n.pages[0].lines[0].text;
}

std::map<std::string, int> EventRuntime::stubCalls() const { return vm_ ? vm_->stubCalls() : std::map<std::string, int>(); }

} // namespace cr2
