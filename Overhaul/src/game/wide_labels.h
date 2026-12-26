// Words in the menus which the US game shows wider than this one does.
#pragma once
#include "game/layout.h"

namespace dw5::wide_labels {

// The English pictures are there. Until then Widen does nothing: the original ones fit as they are.
void Enable();

// The game cuts its labels out of a picture, to the width the Chinese or Japanese words had. If the piece is
// such a label, it gets the width the picture from the US disc has. texture_size: as in the piece's own number
// of the texture, the powers of two of width (low byte) and height. Returns which label it is, or nullptr.
const char* Widen(layout::Quad& q, unsigned texture_size);

}  // namespace dw5::wide_labels
