#pragma once

namespace storm::bi
{

enum class ImageSource
{
    Picture, // `picture` of the picture list `group`
    Texture, // `texture` and `uv`
    None,    // neither: the element stands with no image
};

// Which source an image element the scripts describe in attributes takes. A picture needs both its group and its
// name and wins over a texture; with either missing the element takes its texture, and with no texture it has no
// image. The newer games keep such elements as placeholders (CL's cannon health signs get their picture only once a
// side is damaged and stay transparent until then).
inline ImageSource ElementImageSource(const char *texture, const char *group, const char *picture)
{
    if (group && *group && picture && *picture)
        return ImageSource::Picture;
    if (texture && *texture)
        return ImageSource::Texture;
    return ImageSource::None;
}

} // namespace storm::bi
