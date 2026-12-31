// The keyboard: a ring over what can be tapped (Host::Press), moved by the arrows and Tab, tapped by Enter.
#include "host_impl.h"

namespace storm::ui
{
namespace
{
Rml::Element *Scroller(Rml::Element *element)
{
    for (element = element->GetParentNode(); element; element = element->GetParentNode())
        if (element->GetComputedValues().overflow_y() != Rml::Style::Overflow::Visible &&
            element->GetScrollHeight() > element->GetClientHeight() + 1.0f)
            return element;
    return nullptr;
}

// How far `to` is from `from` going `key`'s way: the way itself, and twice what it lies aside. Negative: not that way.
float Distance(const Rml::Rectanglef &from, const Rml::Rectanglef &to, Key key)
{
    const Rml::Vector2f way = to.Center() - from.Center();
    const bool across = key == Key::Left || key == Key::Right;
    // Up and down are to another line, not from a sign to its own row.
    if (!across && std::min(from.Bottom(), to.Bottom()) - std::max(from.Top(), to.Top()) >
                       0.5f * std::min(from.Height(), to.Height()))
        return -1.0f;
    const float ahead = (across ? way.x : way.y) * (key == Key::Left || key == Key::Up ? -1.0f : 1.0f);
    // Boxes that overlap across the way are in line however wide they are.
    const float aside = across ? std::max({0.0f, to.Top() - from.Bottom(), from.Top() - to.Bottom()})
                               : std::max({0.0f, to.Left() - from.Right(), from.Left() - to.Right()});
    return ahead < 1.0f ? -1.0f : ahead + 2.0f * aside;
}

// A part of another one: the sign at a row's end.
bool Within(const Rml::Rectanglef &part, const Rml::Rectanglef &whole)
{
    return part != whole && part.Left() >= whole.Left() && part.Right() <= whole.Right() && part.Top() >= whole.Top() &&
           part.Bottom() <= whole.Bottom();
}
} // namespace

// What the ring can be on: what a finger could tap now, and what a list it could scroll keeps out of view.
std::vector<HostImpl::Tappable> HostImpl::FocusStops()
{
    std::vector<Tappable> all;
    for (int d = 0; d < context_->GetNumDocuments(); ++d)
        if (Rml::ElementDocument *document = context_->GetDocument(d);
            document && document != overlay_ && document->IsVisible())
            MapTaps(document, all);
    std::vector<Rml::Element *> scrollers;
    for (const Tappable &tap : all)
        if (tap.reach)
            if (Rml::Element *scroller = Scroller(tap.part))
                scrollers.push_back(scroller);
    std::vector<Tappable> stops;
    for (Tappable &tap : all)
        if (!tap.disabled && !tap.hold && tap.verb != "dismiss" && // the screen around a dialog: Escape is its key
            (tap.reach ||
             (!tap.InView() && std::find(scrollers.begin(), scrollers.end(), Scroller(tap.part)) != scrollers.end())))
            stops.push_back(std::move(tap));
    return stops;
}

const HostImpl::Tappable *HostImpl::Focused(const std::vector<Tappable> &stops) const
{
    size_t nth = focus_.nth;
    for (const Tappable &stop : stops)
        if (stop.id == focus_.id && stop.verb == focus_.verb && nth-- == 0)
            return &stop;
    return nullptr;
}

// Where the ring comes on: the main button; without one the part nearest to where the ring was (the first when it was
// nowhere), a dangerous one only when there is nothing else.
const HostImpl::Tappable &HostImpl::FirstStop(const std::vector<Tappable> &stops) const
{
    const auto variant = [](const Tappable &stop) { return stop.component->Props().value("variant", std::string()); };
    const Tappable *best = nullptr;
    float least = 0.0f;
    for (const Tappable &stop : stops)
    {
        if (variant(stop) == "primary")
            return stop;
        const float distance =
            ring_.Height() > 0.0f ? (stop.box.Center() - ring_.Center()).Magnitude() : float(&stop - stops.data());
        if (variant(stop) != "danger" && (!best || distance < least))
            best = &stop, least = distance;
    }
    return best ? *best : stops.front();
}

void HostImpl::FocusOn(const std::vector<Tappable> &stops, const Tappable &stop)
{
    focus_ = {true, stop.id, stop.verb, 0};
    for (const Tappable *before = stops.data(); before != &stop; ++before)
        focus_.nth += before->id == stop.id && before->verb == stop.verb;
    if (stop.shown.Height() < stop.box.Height() - 1.0f || stop.shown.Width() < stop.box.Width() - 1.0f)
        stop.part->ScrollIntoView(Rml::ScrollIntoViewOptions(Rml::ScrollAlignment::Nearest));
}

void HostImpl::Press(Key key)
{
    if (Holding())
        return; // what comes is not laid out: nothing to move over yet
    changed_ = true;
    const std::vector<Tappable> stops = FocusStops();
    if (stops.empty())
        return;
    const Tappable *at = focus_.on ? Focused(stops) : nullptr;
    if (!at)
    {
        FocusOn(stops, FirstStop(stops));
        return;
    }
    if (key == Key::Enter)
    {
        const Rml::Vector2f middle = at->shown.Center();
        Touch(TouchPhase::Down, kKeyPointer, middle.x, middle.y);
        Touch(TouchPhase::Up, kKeyPointer, middle.x, middle.y);
        return;
    }
    if (key == Key::Next || key == Key::Previous)
    {
        const size_t index = size_t(at - stops.data());
        FocusOn(stops, stops[(index + (key == Key::Next ? 1 : stops.size() - 1)) % stops.size()]);
        return;
    }
    // Up and down go from row to row: their signs, some of them dangerous, are beside them.
    const auto passed = [&](const Tappable &stop) {
        return (key == Key::Up || key == Key::Down) &&
               std::any_of(stops.begin(), stops.end(),
                           [&](const Tappable &other) { return Within(stop.box, other.box); });
    };
    const Tappable *nearest = nullptr;
    float least = 0.0f;
    for (const Tappable &stop : stops)
        if (const float distance = Distance(at->box, stop.box, key);
            distance >= 0.0f && (!nearest || distance < least) && !passed(stop))
            nearest = &stop, least = distance;
    if (nearest)
        FocusOn(stops, *nearest);
}

void HostImpl::HideFocus()
{
    focus_ = {};
    ring_ = Rml::Rectanglef::FromSize({0, 0});
    if (Rml::Element *ring = overlay_ ? overlay_->GetElementById("focus") : nullptr)
        ring->SetClass("on", false);
}

// Draws the ring around its part as laid out now; true when it moved. A part that is gone (another screen, a dialog
// over it) gives the ring to the place a first key would.
bool HostImpl::PlaceFocusRing()
{
    Rml::Element *ring = overlay_ ? overlay_->GetElementById("focus") : nullptr;
    if (!ring || Holding())
        return false;
    std::vector<Tappable> stops = FocusStops();
    const Tappable *at = Focused(stops);
    if (!at)
    {
        if (stops.empty())
        {
            HideFocus();
            return true;
        }
        FocusOn(stops, FirstStop(stops));
        changed_ = true;
        at = Focused(stops);
    }
    if (at->box == ring_)
        return false;
    ring_ = at->box;
    const float gap = 2.0f * config_.density;
    const auto place = [ring](Rml::PropertyId id, float px) {
        ring->SetProperty(id, Rml::Property(px, Rml::Unit::PX));
    };
    place(Rml::PropertyId::Left, ring_.Left() - gap);
    place(Rml::PropertyId::Top, ring_.Top() - gap);
    place(Rml::PropertyId::Width, ring_.Width() + 2.0f * gap);
    place(Rml::PropertyId::Height, ring_.Height() + 2.0f * gap);
    ring->SetClass("on", true);
    return true;
}
} // namespace storm::ui
