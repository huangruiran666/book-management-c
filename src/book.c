#include "book.h"

static const char *CATEGORY_NAMES[CAT_COUNT] = {
    "Fiction", "Science", "Technology", "History",
    "Children", "Art", "Economics", "Other",
};

const char *book_category_name(BookCategory c) {
    if (c < 0 || c >= CAT_COUNT) return "Unknown";
    return CATEGORY_NAMES[c];
}
