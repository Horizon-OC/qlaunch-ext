/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

struct MenuHostApi;
struct LayoutTouch;

namespace S2Scene {

    /// @brief Read <packDir>/assets/layouts/home.json and the picture it names.
    /// The picture uploads on first draw.
    /// @param packDir Theme pack directory (may be null).
    /// @return True when both files are usable.
    bool Load(const char *packDir);

    /// @brief Free the picture.
    void Unload(const MenuHostApi *host);

    /// @brief Start a title: select it, close other software first (after asking), or say that its card is missing.
    /// It starts once the animations before that have played.
    void Start(const MenuHostApi *host, unsigned long long titleId, unsigned long long held);

    /// @brief A title was deleted while the list was held: once nothing covers the home screen its tile fades,
    ///        and then the list is let go (holdTitles).
    void Remove(unsigned long long titleId);

    /// @brief True while a dialog of the home screen is open; input belongs to it.
    bool IsAsking();

    /// @brief True while a title starts or resumes: there is no input until the menu is back or it failed.
    bool IsLeaving();

    /// @brief One frame of that.
    void StepLeave(const MenuHostApi *host);

    /// @brief The menu is back in front of the software.
    void Return(const MenuHostApi *host);

    /// @brief The cue of the HOME Button.
    void PlayHome();

    /// @brief What covers the whole screen on the way to software and back. Draw it last.
    void DrawFade(const MenuHostApi *host);

    /// @brief Stop asking and leaving. The caller removes the dialog.
    void Drop();

    /// @brief Draw the whole S2 home.
    /// @param host Layout host API.
    /// @param covered Another screen is open on top: no cursor and no footer.
    /// @param dialog A dialog is open on top: no cursor.
    void Draw(const MenuHostApi *host, bool covered, bool dialog);

    /// @brief Handle buttons and touch for the S2 home.
    /// @param host Layout host API.
    /// @param down Buttons pressed this frame.
    /// @param held Buttons held.
    /// @param touches Touch frame (may be null when untouched).
    /// @param touchCount Touch point count.
    void Input(const MenuHostApi *host, unsigned long long down, unsigned long long held,
               const LayoutTouch *touches, int touchCount);

} /* namespace S2Scene */
