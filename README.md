# Playlist

## Introduction
`Playlist` is a memory-efficient C++ container designed to manage sequences of tracks and their associated playback parameters.

It is built to handle scenarios where the same track may appear multiple times in a list (e.g., a "repeat" or "queue" function) but should only be stored in memory once. It uses **Copy-On-Write (COW)** to ensure high performance and low memory footprint.

## Key Capabilities

* **Deduplicated Storage:** Unique tracks and their parameters are stored only once, regardless of how many times they appear in the playback sequence.
* **Performance:** Implements Copy-On-Write (COW) optimization, making copying playlists cheap and fast.
* **Reliability:** Guarantees strong exception safety for all operations.
* **Flexible Iteration:**
    * **Playback Order:** Iterate through the sequence as it should be played (`play_iterator`).
    * **Library View:** Iterate through unique tracks in sorted order (`sorted_iterator`).

## Technical Requirements
To use this container, your data types must meet specific criteria:
* **Track Type (`T`):** Must be copy-constructible, move-constructible, and support comparison operators (for sorting/uniqueness).
* **Parameter Type (`P`):** Must be copy-constructible.

## Usage Example

```cpp
#include "playlist.h"
#include <string>
#include <iostream>

// Your Track type (must be comparable)
struct AudioTrack {
    std::string title;
    // Comparisons are required for internal deduplication
    bool operator<(const AudioTrack& other) const { return title < other.title; }
};

// Your Parameters (e.g., volume, eq settings, start time)
struct PlaybackSettings {
    int volume;
};

int main() {
    cxx::playlist<AudioTrack, PlaybackSettings> my_playlist;

    // Add tracks with specific settings
    my_playlist.push_back({"track_1"}, {11});
    my_playlist.push_back({"track_2"}, {8});

    // Iterate in playback order
    for (auto it = my_playlist.play_begin(); it != my_playlist.play_end(); ++it) {
        auto [track, settings] = my_playlist.play(it);
        std::cout << "Now Playing: " << track.title 
                  << " [Vol: " << settings.volume << "]\n";
    }
}