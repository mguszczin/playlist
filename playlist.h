/*
 * A generic, Copy-on-Write (CoW) `playlist` container that efficiently manages
 * a playback queue alongside a track registry. It optimizes memory by storing
 * unique track instances and uses a hybrid map/list architecture to ensure
 * iterator stability. It exposes opaque iterators (see PlaylistIteratorWrapper)
 * to strictly encapsulate data access. Authors: Bartosz Łakomy, Marcin Guszczin
 */
#ifndef PLAYLIST_H
#define PLAYLIST_H

#include <iterator>
#include <list>
#include <map>
#include <memory>
#include <stdexcept>
#include <utility>

namespace cxx {

    /* Forward declaration of playlist, will be used in iterator teplate class
     */
    template <typename T, typename P> class playlist;

    namespace detail {
        /*
         * A wrapper around an internal iterator that allows traversal
         * (incrementing) and comparison, but intentionally restricts data
         * access. This iterator does not support dereferencing (* or ->).
         * Access to the actual data is handled by the Playlist interface
         * directly to maintain encapsulation.
         */
        template <std::forward_iterator IteratorType>
        class PlaylistIteratorWrapper {
            template <typename T, typename P> friend class cxx::playlist;

          private:
            IteratorType current_;

            /* Allow construction only by the playlist class */
            PlaylistIteratorWrapper() = default;

            explicit PlaylistIteratorWrapper(IteratorType iter) : current_(iter)
            {}

          public:
            PlaylistIteratorWrapper &
            operator=(const PlaylistIteratorWrapper &other) = default;

            bool operator==(const PlaylistIteratorWrapper &other) const
            {
                return current_ == other.current_;
            }
            bool operator!=(const PlaylistIteratorWrapper &other) const
            {
                return current_ != other.current_;
            }

            /* Prefix increment. */
            PlaylistIteratorWrapper &operator++()
            {
                ++current_;
                return *this;
            }

            /* Postfix increment. */
            PlaylistIteratorWrapper operator++(int)
            {
                PlaylistIteratorWrapper temp = *this;
                ++(*this);
                return temp;
            }
        };
    } /* Namespace detail. */

    /**
     * ARCHITECTURE:
     * This class uses a hybrid "Map + List" architecture to manage a playback
     * queue alongside a unique track registry.
     * - Storage: Utilizes std::shared_ptr to share data between copies until
     * modification (CoW).
     * - Internal Classes:
     * - `std::map` (TrackMap): Owns track keys (T) and metadata (see
     * TrackMetaData).
     * - `std::list` (SortedTrackList): Maintains a sorted view of the library.
     * - `std::list` (PlaylistList): Maintains the playback sequence.
     * * ITERATORS:
     * Uses `detail::PlaylistIteratorWrapper` to provide "Opaque Iterators".
     * Users can traverse the list, but cannot dereference iterators directly.
     * Access to data is mediated by `play()`, `pay()`, and `params()` to
     * enforce encapsulation.
     * * EXCEPTION SAFETY:
     * - **Strong Guarantee:** All modification methods (`push_back`, `remove`,
     * `pop_front`) ensure that if an exception occurs (e.g., allocation
     * failure), the playlist state remains unchanged.
     * - **No-Throw Guarantee:** Accessors, const iterators, and move operations
     * are `noexcept`
     */
    template <typename T, typename P> class playlist {

        /**
         * CORE ARCHITECTURE:
         * We utilize a 3-container design. The foundation is "Iterator
         * Stability": we use std::map and std::list because iterators to their
         * elements remain valid even when other elements are added or deleted.
         */
        struct TrackMetaData;
        struct PlaylistEntry;

        /**
         * This is the owner of track data.
         * 1. Stores 'TrackMetaData' for every Track T, which contains iterators
         * pointing to this track's positions in the PlaylistList and iterator
         * to Sortedlist(see TrackMetaData definition)
         * 2. This allows O(log) removal of this track from ALL lists (by
         * following the iterators in metadata) without searching.
         * 3. Enables fast existence checks (log N) during push_back.
         */
        using TrackMap = std::map<T, TrackMetaData>;
        using TrackMapIter = typename TrackMap::iterator;

        /**
         * Guarantees strict O(1) traversal latency for our sorted iterator
         * 1. std::map iterator increment is only amortized O(1) (worst case
         * O(log N) when climbing the tree).
         * 2. std::list guarantees constant time O(1) for every single increment
         * operation, ensuring predictable performance.
         */
        using SortedTrackList = std::list<TrackMapIter>;
        using SortedTrackIter = typename SortedTrackList::iterator;

        /*
         * We use std::list (instead of vector) so that we can remove a track
         * from the middle of this index in O(1) time (using the iterator
         * stored in TrackMetaData) without shifting all other elements.
         */
        using PlaylistList = std::list<PlaylistEntry>;
        using PlaylistIter = typename PlaylistList::iterator;

        /**
         * Represents a single item in the Playback Queue (PlaylistList).
         * Acts as a lightweight proxy: it holds playback settings but links
         * back to the TrackMap for the heavy metadata.
         */
        struct PlaylistEntry {
            /**
             * The "Foreign Key" link to the primary storage.
             * Points to the stable TrackMap node. usage: `iter->first` (used in
             * play_iterator).
             */
            TrackMapIter registry_iter_;

            /* Parameter for our playlist entry */
            P params_;
        };

        /**
         * This struct acts as the "Connectivity Hub" of the architecture.
         * Instead of storing song data, it stores iterators
         * to every other list where this Track (T) resides.
         * * Purpose:
         * Enables the Primary Map to instantly locate and remove this track
         * from the SortedList and PlaybackQueue in O(1) time, keeping all
         * containers in sync without linear searches.
         */
        struct TrackMetaData {
            /** Back-pointer to the Sorted List.
             * Stores the exact location of this track in the `sorted_tracks_`
             * list. Enables the Map to remove the entry from the sorted list in
             * strict O(1) time, completely bypassing the need for a linear
             * search.
             */
            SortedTrackIter sorted_iter_;

            /**
             * Registry of Playback Instances.
             * A collection of iterators pointing to every specific position
             * where this track appears in the main playback queue
             * (`track_list_`). Allows direct O(1) access to remove (or update)
             * every instance of this track without iterating through the entire
             * playlist queue.
             */
            std::list<PlaylistIter> positions_;
        };

        /**
         *  The internal data container that implements the Copy-on-Write (CoW)
         * mechanism.
         * * This struct acts as the shared state between multiple `playlist`
         * instances.
         * - **CoW Implementation:** When a `playlist` is copied, it simply
         * shares a `std::shared_ptr` to this `Storage` (cheap, O(1)). A deep
         * copy (bifurcation) is only performed when a modification occurs
         * (e.g., `push_back`) and the storage is currently shared.
         * - **Synchronization:** Manages the three internal containers
         * (`tracks_storage_`, `sorted_tracks_`, `track_list_`) ensuring they
         * remain consistent during updates.
         */
        struct Storage {
            TrackMap tracks_storage_;
            SortedTrackList sorted_tracks_;
            PlaylistList track_list_;

          private:
            /*
             * Helper: Inserts a new map iterator into the sorted list in the
             * correct position. Private because it assumes the key is already
             * in the map but not in the list.
             */
            void add_new_element_to_sorted_list(TrackMapIter iter)
            {
                TrackMapIter next_map_it = std::next(iter);

                auto pos_to_insert_at = (next_map_it == tracks_storage_.end())
                                            ? sorted_tracks_.end()
                                            : next_map_it->second.sorted_iter_;

                SortedTrackIter new_it =
                    sorted_tracks_.insert(pos_to_insert_at, iter);

                iter->second.sorted_iter_ = new_it;
            }

          public:
            Storage() = default;

            /**
             * This constructor is the "Safety Valve" of the Copy-on-Write
             * mechanism.
             * - When `detach()` requires a new independent copy, this
             * constructor rebuilds the entire storage from scratch by iterating
             * the source playlist queue.
             * - By using the public-facing logic (iterating the list and
             * calling `push_back`), it guarantees that the new `Storage`
             * instance has valid, self-referential iterators.
             * - Exception Safety: If an allocation fails during copy, the
             * exception propagates, and the original object remains untouched.
             */
            Storage(const Storage &other)
            {
                for (const PlaylistEntry &old_entry : other.track_list_) {
                    const T &track_val = old_entry.registry_iter_->first;
                    const P &params = old_entry.params_;

                    push_back(track_val, params);
                }
            }

            /**
             * Adds a track to the playlist with Strong Exception Safety.
             * * This method implements a "Transaction-like" insertion. It
             * involves 4 stages:
             * 1. Insert into Map (if key not present).
             * 2. Insert into Sorted List (if key wasn't present)
             * 3. Insert into Track List.
             * 4. Link Track List entry back to Map (Metadata).
             * Time complexity: O(log n)
             */
            void push_back(const T &track, const P &params)
            {
                auto [map_iterator, was_inserted] =
                    tracks_storage_.try_emplace(track);

                /* Boolean added for proper rollback */
                bool new_addition = false;

                try {
                    if (was_inserted) {
                        add_new_element_to_sorted_list(map_iterator);
                        new_addition = true;
                    }

                    track_list_.push_back({map_iterator, params});
                    auto new_list_it = std::prev(track_list_.end());
                    try {
                        map_iterator->second.positions_.push_back(new_list_it);
                    } catch (...) {
                        track_list_.pop_back();
                        throw;
                    }

                } catch (...) {
                    if (was_inserted) {
                        if (new_addition) {
                            sorted_tracks_.erase(
                                map_iterator->second.sorted_iter_);
                        }
                        tracks_storage_.erase(map_iterator);
                    }
                    throw;
                }
            }

            /**
             * Removes the entry from `track_list_` and updates the metadata in
             * `tracks_storage_`. If this is the last instance of the track, it
             * is also removed from the registry (Garbage Collection).
             * * @complexity **Amortized O(1)**
             * - Case 1 (Multi-instance):** Strict O(1). Only involves
             * linked-list removals.
             * - Case 2 (Last instance):** Amortized O(1). Triggers
             * `std::map::erase(iterator)`. While tree rebalancing can
             * technically be O(log N) in the worst case, this cost is amortized
             * against the initial O(log N) insertion cost in `push_back()`.
             */
            void pop_front() noexcept
            {
                PlaylistEntry &entry = track_list_.front();
                auto map_it = entry.registry_iter_;

                map_it->second.positions_.pop_front();

                if (map_it->second.positions_.empty()) {
                    sorted_tracks_.erase(map_it->second.sorted_iter_);
                    tracks_storage_.erase(map_it);
                }

                track_list_.pop_front();
            }

            /* Checks if a track exists in the registry. Complexity: O(log N) */
            bool is_track_present(const T &track) const
            {
                return tracks_storage_.find(track) != tracks_storage_.end();
            }

            /**
             * Removes a track from ALL containers (Queue, SortedIndex, Map).
             * Complexity: O(K) where K is the number of occurrences of this
             * track.
             */
            void remove(TrackMapIter map_it) noexcept
            {
                for (auto track_it : map_it->second.positions_) {
                    track_list_.erase(track_it);
                }

                sorted_tracks_.erase(map_it->second.sorted_iter_);
                tracks_storage_.erase(map_it);
            }

            /**
             * Resets all internal containers to empty state. Complexity: O(N)
             * where N is the maximal size of all 3 containers
             */
            void clear() noexcept
            {
                track_list_.clear();
                sorted_tracks_.clear();
                tracks_storage_.clear();
            }
        };

      private:
        /* Shared state. Multiple playlists point here until a write occurs
         * (CoW). */
        std::shared_ptr<Storage> storage_;

        /* * Prevents sharing this storage with new copies if mutable references
         * (e.g., via params()) are currently exposed to the user.
         */
        bool is_shareable = true;

        /* Ensures exclusive ownership before modification. */
        void detach()
        {
            if (!storage_)
                storage_ = std::make_shared<Storage>();
            else if (!storage_.unique())
                storage_ = std::make_shared<Storage>(*storage_);
        }

      public:
        playlist() : storage_(std::make_shared<Storage>()) {}

        /* Copy Constructor: Implements the CoW logic. */
        playlist(const playlist &other)
        {
            /* Case where we are initialized with moved object */
            if (!other.storage_) {
                storage_ = std::make_shared<Storage>();
                return;
            }

            if (other.is_shareable)
                storage_ = other.storage_;
            else
                storage_ = std::make_shared<Storage>(*other.storage_);
        }

        /* Steals the storage pointer and resets 'other' to a clean, valid
         * state. */
        playlist(playlist &&other) noexcept
            : storage_(std::move(other.storage_)),
              is_shareable(other.is_shareable)
        {
            other.is_shareable = true;
            other.storage_ = nullptr;
        }

        ~playlist() = default;

        playlist &operator=(playlist other) noexcept
        {
            std::swap(storage_, other.storage_);
            std::swap(is_shareable, other.is_shareable);
            return *this;
        }

        void push_back(const T &track, const P &params)
        {
            detach();
            storage_->push_back(track, params);
        }

        void pop_front()
        {
            if (storage_->track_list_.empty())
                throw std::out_of_range("pop_front, playlist empty");

            detach();
            storage_->pop_front();
        }

        std::pair<const T &, const P &> front()
        {
            if (storage_->track_list_.empty()) {
                throw std::out_of_range("front, playlist empty");
            }

            auto &entry = storage_->track_list_.front();
            return {entry.registry_iter_->first, entry.params_};
        }

        void remove(const T &track)
        {
            if (!storage_->is_track_present(track))
                throw std::invalid_argument("remove, unknown track");

            detach();
            auto map_it = storage_->tracks_storage_.find(track);
            storage_->remove(map_it);
        }

        void clear()
        {
            detach();
            storage_->clear();
        }

        size_t size() const noexcept
        {
            return storage_ ? storage_->track_list_.size() : 0;
        }

        /*
         * Opaque iterator for traversing the Library (Sorted Index).
         * - Iterates over unique tracks in the order defined by the internal
         * sorted list.
         * - "Opaque": Cannot be dereferenced directly. Use `pay(iterator)` to
         * access the Track ID and occurrence count.
         */
        using sorted_iterator =
            detail::PlaylistIteratorWrapper<SortedTrackIter>;

        sorted_iterator sorted_begin() const noexcept
        {
            return sorted_iterator(storage_->sorted_tracks_.begin());
        }

        sorted_iterator sorted_end() const noexcept
        {
            return sorted_iterator(storage_->sorted_tracks_.end());
        }

        /* * Opaque iterator for traversing the Playback Queue.
         * - Represents the actual sequence of tracks (including duplicates)
         * that the user hears.
         * - Use `play()` to inspect data or `params()` to modify playback
         * settings.
         */
        using play_iterator = detail::PlaylistIteratorWrapper<PlaylistIter>;

        play_iterator play_begin() const noexcept
        {
            return play_iterator(storage_->track_list_.begin());
        }

        play_iterator play_end() const noexcept
        {
            return play_iterator(storage_->track_list_.end());
        }

        const std::pair<const T &, const P &>
        play(const play_iterator &it) const noexcept
        {
            auto list_iter = it.current_;
            auto map_iter = list_iter->registry_iter_;

            return {map_iter->first, list_iter->params_};
        }

        const std::pair<const T &, size_t>
        pay(const sorted_iterator &it) const noexcept
        {
            auto map_iter = *it.current_;

            const T &track_id = map_iter->first;
            size_t count = map_iter->second.positions_.size();

            return {track_id, count};
        }

        /**
         * Returns a reference to modifiable parameters.
         * 1. Triggers CoW (detach) if storage is shared.
         * 2. "Pins" the storage (!is_shareable) to ensure this exposed
         * reference remains valid and isolated.
         * 3. Re-maps the iterator to the new storage if detachment occurred.
         */
        P &params(const play_iterator &it)
        {
            is_shareable = false;
            if (storage_.unique())
                return it.current_->params_;

            auto dist =
                std::distance(storage_->track_list_.begin(), it.current_);
            detach();

            auto new_it = storage_->track_list_.begin();
            std::advance(new_it, dist);
            return new_it->params_;
        }

        const P &params(const play_iterator &it) const noexcept
        {
            return it.current_->params_;
        }
    };

} /* Namespace cxx. */

#endif