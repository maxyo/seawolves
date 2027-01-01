// What the touch UI gets of a picture node (MobilePictureCollect, mobile_picture.hpp): the active tab of the stock
// screens told by the atlas crop shown, the image's source, the lock, and the save slots.
#include "mobile_picture.hpp"

#include <cassert>
#include <iostream>

// The interface's picture service: the TABS atlas's TabDeSelected artwork.
struct Pictures
{
    bool found = true;
    FXYRECT deselected{0, 0, .5f, .5f};
    bool GetTexturePos(const char *group, const char *name, FXYRECT &out) const
    {
        assert(std::string(group) == "TABS" && std::string(name) == "TabDeSelected");
        out = deselected;
        return found;
    }
} pictures;

// The members of CXI_PICTURE that MobilePictureCollect reads.
struct Picture
{
    const char *m_nodeName = "TABBTN_QUEST";
    const char *m_pcGroupName = nullptr;
    std::string m_mobileTexturePath = "resource/textures/interfaces/tabs.tga.tx";
    std::string m_mobilePictureName;
    void *m_pTex = nullptr;
    struct Vertex
    {
        float tu = 0, tv = 0;
        uint32_t color = 0xffffffff;
    } m_v[4];
    struct
    {
        int left = 0, top = 0, right = 0, bottom = 0;
    } m_rect;
    bool m_bSelected = true, m_bClickable = true, m_bLockStatus = false, m_bMakeBlind = false;
    uint32_t m_dwBlindMax = 0xe1ffffff;
    bool commands = true;
    const Pictures *pPictureService = &pictures;
    bool CheckCommandUsed(int) const
    {
        return commands;
    }
};

int main()
{
    Picture picture;
    picture.m_pcGroupName = "TABS";
    picture.m_v[3].tu = picture.m_v[3].tv = .5f;
    std::string screen = "questbook";
    const auto read = [&] {
        std::vector<MobileWidget> widgets;
        MobilePictureCollect(picture, screen, widgets);
        assert(widgets.size() == 1);
        return widgets.front();
    };
    for (const char *node : {"TABBTN_QUEST", "TABBTN_QUESTARJ", "TABBTN_INFO", "TABBTN_CASHBOOK", "TABBTN_STATISTIC",
                             "TABBTN_SHIP_PLACE", "TABBTN_STOREBOOK", "TABBTN_1", "TABBTN_5"})
    {
        picture.m_nodeName = node;
        assert(read().value == "1");
        picture.m_v[3].tv = 1;
        assert(read().value == "0");
        picture.m_v[3].tv = .5f;
        pictures.found = false;
        assert(read().value.empty());
        pictures.found = true;
    }
    picture.m_nodeName = "TABBTN_QUEST";
    screen = "items"; // the journal's tabs only on the journal
    assert(read().value.empty());
    picture.m_nodeName = "TABBTN_1";
    assert(read().value == "1");
    screen = "questbook";
    for (const char *node : {"TABBTN_QUEST_UNKNOWN", "TABBTN_10", "TABBTN_QUESTARJ2", "ICON"})
    {
        picture.m_nodeName = node;
        assert(read().value.empty());
    }
    picture.m_nodeName = "TABBTN_QUEST";
    picture.m_pcGroupName = "OTHER";
    assert(read().value.empty());
    picture.m_pcGroupName = nullptr;
    assert(read().value.empty());
    picture.m_pcGroupName = "TABS";
    picture.m_bLockStatus = true;
    auto w = read();
    assert(w.value == "1" && !w.enabled && w.actions.empty());
    picture.m_bLockStatus = false;
    w = read();
    assert(w.enabled && w.actions == std::vector<std::string>{"press"});
    picture.commands = false;
    assert(read().actions.empty());
    picture.commands = true;
    // An atlas whose TabDeSelected is empty: the active tab is the one drawn, another is still pressed. The picture
    // service moves every edge half a texel inwards, so an empty crop comes inside out, and it finds no texture for it.
    const std::string atlas = picture.m_mobileTexturePath;
    pictures.deselected = {.001f, .502f, -.001f, .498f};
    picture.m_nodeName = "TABBTN_1";
    w = read();
    assert(w.value == "1" && w.images.size() == 1);
    picture.m_v[0].tu = .001f;
    picture.m_v[0].tv = .502f;
    picture.m_v[3].tu = -.001f;
    picture.m_v[3].tv = .498f;
    picture.m_mobileTexturePath.clear();
    w = read();
    assert(w.value == "0" && w.images.empty() && w.actions == std::vector<std::string>{"press"});
    picture.m_pcGroupName = "OTHER"; // not a tab: a picture that draws nothing is no picture
    std::vector<MobileWidget> nothing;
    MobilePictureCollect(picture, screen, nothing);
    assert(nothing.empty());
    pictures.deselected = {0, 0, .5f, .5f};
    picture.m_mobileTexturePath = atlas;
    picture.m_v[0].tu = picture.m_v[0].tv = 0;
    picture.m_v[3].tu = picture.m_v[3].tv = .5f;
    // The image's source: the atlas entry, else the texture and the rectangle shown.
    picture.m_pcGroupName = "PERK_ENABLE";
    picture.m_mobilePictureName = "BasicDefense";
    w = read();
    assert(w.images.front().source.kind == "atlas" && w.images.front().source.group == "PERK_ENABLE" &&
           w.images.front().source.image == "BasicDefense");
    picture.m_mobilePictureName.clear(); // edited UVs: no longer the atlas entry
    w = read();
    assert(w.images.front().source.kind == "texture" && w.images.front().source.image == "interfaces/tabs" &&
           w.images.front().source.uv[2] == .5f && w.images.front().source.uv[3] == .5f);
    // A blinking picture's colour changes every frame, the model does not: each other model is another build of the UI.
    picture.m_bMakeBlind = true;
    picture.m_v[0].color = 0x32ffffff;
    const auto dim = read().images;
    picture.m_v[0].color = 0x80ffffff;
    assert(read().images == dim);
    picture.m_bMakeBlind = false;
    assert(read().images != dim);
    picture.m_v[0].color = 0xffffffff;
    // Its place on the screen, which another node's points are measured from.
    picture.m_rect = {240, 60, 1670, 1080};
    w = read();
    assert(w.context["left"] == "240" && w.context["top"] == "60" && w.context["right"] == "1670" &&
           w.context["bottom"] == "1080");
    // A video or no texture: nothing to show.
    picture.m_pTex = &picture;
    std::vector<MobileWidget> hidden;
    MobilePictureCollect(picture, screen, hidden);
    picture.m_pTex = nullptr;
    picture.m_mobileTexturePath.clear();
    MobilePictureCollect(picture, screen, hidden);
    assert(hidden.empty());
    picture.m_nodeName = "SAVEIMG1";
    picture.m_bMakeBlind = true;
    w = read();
    assert(w.type == "save" && w.index == 0 && w.value == "1" && w.enabled);
    picture.m_nodeName = "SAVEIMG10";
    picture.m_bLockStatus = true;
    w = read();
    assert(w.type == "save" && w.index == 9 && !w.enabled);
    assert(MobileSaveSlot("SAVEIMG11") == -1 && MobileSaveSlot(nullptr) == -1);
    std::cout << "PASS picture collection: tabs, image source atlas/texture, video, lock and save slots\n";
}
