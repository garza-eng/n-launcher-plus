# N Launcher+ 0.6.0

## Installing from the source ZIP

Merge the included src, .github and docs folders into your existing fork. Keep the rest of the repository, including config/n-plus.jpg. Commit the eight build files plus this guide. After GitHub Actions finishes, download n-launcher-plus-test and extract n-launcher.nro. The sounds are embedded. Keep a backup of your previous NRO and appearance.cfg when testing.

## Library

| Control | Action |
| --- | --- |
| R3 (press the right stick) | Open Library view |
| R3 then A | Search the custom and original titles. Press + to apply or X to cancel |
| R3 then X | Show previously launched titles, newest first. Repeat to include unplayed titles |
| R3 then Favorites only | Filter either system by favorites |
| R3 then Collections | Open a virtual folder. Use + to create, X to rename, Y then A to delete |
| X then Collections | Toggle membership for the selected game with A. A new collection created here includes this game |
| R3 then Sort | Change between manual, A–Z, recently played and recently added with left or right |
| R3 then Grid | Choose 3, 4, 5 or 6 covers per row. The 3-wide view uses one row of large covers |
| B in the library | Clear active filters. Sorting and grid size stay saved |
| X then X | Rescan. On an empty shelf press X once |
| L then X | Sound controls. Use up/down to choose a row and left/right to change it |

Search, favorites, recently played and one collection can be combined. ZL and ZR still switch platforms. Manual reordering requires Manual sort with filters cleared. Collections are virtual. Deleting one leaves the games intact. Up to 64 collections can be saved.

Recently added uses the first scan on which the launcher saw a title. Existing titles share the initial scan. Recently played tracks launches from this version onward. The launcher can observe handoff, not whether the title reaches its main menu. Neither history can reconstruct older activity.

## Audio and launch

Menu and launch sounds default to on with 70% volume. The slider moves in 5% steps. The Pebble sounds are Move, Back, Error, Favorite and Slide. Mist provides Select, Tab and Snap. If audio output is unavailable, the launcher remains usable and the Sound page shows the status.

B cancels during the controller slide. After preparation succeeds, the launcher zooms toward the screen and fades to black for about 350 ms. The remaining handoff time depends on the game and SD card. If launch fails the error dialog takes over. For late stutters, check /switch/n-launcher/logs/animation.log on the SD. Its opening, loading and zoom sections show frame counts, timeouts and durations in microseconds.

## Quick device check

1. Verify the Homebrew Menu shows N Launcher+ 0.6.0 and the N+ icon.
2. Try rapid navigation, both tabs and a favorite. Mute only menu sounds and launch a game to test the separate launch setting.
3. Check one launch per platform, including a slower game. Confirm the snap, zoom and transition to black.
4. Search a renamed title, add it to two collections, remove one membership and clear filters.
5. Restart to check the grid, audio, favorites, collections and launch order. Rescan after adding another title to check recently added.
