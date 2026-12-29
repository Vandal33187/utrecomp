#pragma once

namespace ut {
    void look_for_update(); // once, in the background
    int newer_changes(); // how many the version on GitHub has that this one hasn't, 0 while it isn't known
    void open_project_page();
}
