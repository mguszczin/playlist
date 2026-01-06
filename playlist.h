/*
 * A generic, Copy-on-Write (CoW) `playlist` container that efficiently manages
 * a playback queue alongside a track registry. It optimizes memory by storing
 * unique track instances and uses a hybrid map/list architecture to ensure
 * iterator stability. It exposes opaque iterators (see PlaylistIterator)
 * to strictly encapsulate data access.
 * Authors: Bartosz Łakomy, Marcin Guszczin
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
     * Uses `detail::PlaylistIterator` to provide "Opaque Iterators".
     * Users can traverse the list, but cannot dereference iterators directly.
     * Access to data is mediated by `play()`, `pay()`, and `params()` to
     * enforce encapsulation.
     * * EXCEPTION SAFETY:
     * - **Strong Guarantee:** All modification methods (`push_back`, `remove`,
     * `pop_front`) ensure that if an exception occurs (e.g., allocation
     * failure), the playlist state remains unchanged.
     * - **No-Throw Guarantee:** Accessors, const iterators, and move operations
     * are `noexcept`
     * NOTE:
     * We will treat nullptr to Storage as empty playlist.
     * This will allow us to make methods like move constructor non-throwable
     */
    template <typename T, typename P> class playlist {
      private:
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
         * copy is only performed when a modification occurs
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
            Storage() noexcept = default;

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

                /* Boolean variables added for proper rollback */
                bool added_to_sorted_list = false;
                bool added_to_track_list = false;

                try {
                    if (was_inserted) {
                        add_new_element_to_sorted_list(map_iterator);
                        added_to_sorted_list = true;
                    }

                    track_list_.push_back({map_iterator, params});
                    added_to_track_list = true;

                    auto new_list_it = std::prev(track_list_.end());
                    ;
                    map_iterator->second.positions_.push_back(new_list_it);
                } catch (...) {
                    if (added_to_sorted_list)
                        sorted_tracks_.erase(map_iterator->second.sorted_iter_);

                    if (added_to_track_list)
                        track_list_.pop_back();

                    if (was_inserted)
                        tracks_storage_.erase(map_iterator);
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
        };

        /*
         * An internal iterator that allows traversal
         * (incrementing) and comparison, but intentionally restricts data
         * access. This iterator does not support dereferencing (* or ->).
         * Access to the actual data is handled by the Playlist interface
         * directly to maintain encapsulation.
         * We maintain a pointer to the parent playlist to ensure iterator
         * provenance. This allows us to distinguish between iterators that
         * point to the same underlying data but originate from different
         * playlist instances.
         */
        template <std::forward_iterator IteratorType> class PlaylistIterator {
          private:
            friend class playlist;

            IteratorType current_;
            const playlist *owning_class_ = nullptr;

            explicit PlaylistIterator(IteratorType iter,
                                      const playlist *owner) noexcept
                : current_(iter), owning_class_(owner)
            {}

          public:
            using iterator_category = typename std::forward_iterator_tag;
            using value_type        = typename std::iterator_traits<IteratorType>::value_type;
            using difference_type   = typename std::iterator_traits<IteratorType>::difference_type;
            using reference         = typename std::iterator_traits<IteratorType>::reference;
            
            PlaylistIterator() noexcept = default;
            PlaylistIterator(const PlaylistIterator &) noexcept = default;

            PlaylistIterator &
            operator=(const PlaylistIterator &other) noexcept = default;

            bool operator==(const PlaylistIterator &other) const noexcept
            {
                return current_ == other.current_ &&
                       owning_class_ == other.owning_class_;
            }
            bool operator!=(const PlaylistIterator &other) const noexcept
            {
                return !(current_ == other.current_);
            }

            /* Prefix increment. */
            PlaylistIterator &operator++() noexcept
            {
                ++current_;
                return *this;
            }

            /* Postfix increment. */
            PlaylistIterator operator++(int) noexcept
            {
                PlaylistIterator temp = *this;
                ++(*this);
                return temp;
            }
        };

      public:
        /**
         * NOTE:
         * The iterators specified below will cause undefined behavior when
         * trying to access elements outside the range provided by begin() and
         * end(), especially when trying to access an empty playlist.
         */

        /*
         * Opaque iterator for traversing the Library (Sorted Index).
         * - Iterates over unique tracks in the order defined by the internal
         * sorted list.
         * - "Opaque": Cannot be dereferenced directly. Use `pay(iterator)` to
         * access the Track ID and occurrence count.
         */
        using sorted_iterator = PlaylistIterator<SortedTrackIter>;

        sorted_iterator sorted_begin() const noexcept
        {
            return storage_
                       ? sorted_iterator(storage_->sorted_tracks_.begin(), this)
                       : sorted_iterator({}, this);
        }

        sorted_iterator sorted_end() const noexcept
        {
            return storage_
                       ? sorted_iterator(storage_->sorted_tracks_.end(), this)
                       : sorted_iterator({}, this);
        }

        /* * Opaque iterator for traversing the Playback Queue.
         * - Represents the actual sequence of tracks (including duplicates)
         * that the user hears.
         * - Use `play()` to inspect data or `params()` to modify playback
         * settings.
         */
        using play_iterator = PlaylistIterator<PlaylistIter>;

        play_iterator play_begin() const noexcept
        {
            return storage_ ? play_iterator(storage_->track_list_.begin(), this)
                            : play_iterator({}, this);
        }

        play_iterator play_end() const noexcept
        {
            return storage_ ? play_iterator(storage_->track_list_.end(), this)
                            : play_iterator({}, this);
        }

        /* Note - we will treat empty storage as nullptr */
        playlist() noexcept : storage_(nullptr), is_shareable(true) {}

        /* Copy Constructor: Implements the CoW logic. */
        playlist(const playlist &other)
            : storage_(!other.storage_
                           ? nullptr
                           : (other.is_shareable
                                  ? other.storage_
                                  : std::make_shared<Storage>(*other.storage_)))
        {}

        /* Move Constructor: Steals the storage pointer and resets 'other' to a
         * clean, valid state. */
        playlist(playlist &&other) noexcept
            : storage_(std::move(other.storage_)),
              is_shareable(other.is_shareable)
        {
            other.clear();
        }

        ~playlist() = default;

        /*
         * Assignment operator, uses copy-and-swap idiom,
         * copy constructor, when taking by value, might throw so we can't
         * declare the function and noexcept
         */
        playlist &operator=(playlist other)
        {
            std::swap(storage_, other.storage_);
            std::swap(is_shareable, other.is_shareable);
            return *this;
        }

        /**
         * Add new element to playlist.
         * Function first pushes back element to temp storage, so that strong
         * exception safety is provided (we don't want to assign a new copy to
         * our object before running a push_back that might throw)
         */
        void push_back(const T &track, const P &params)
        {
            if (storage_.use_count() == 1) {
                storage_->push_back(track, params);
            } else {
                auto temp = storage_ ? std::make_shared<Storage>(*storage_)
                                     : std::make_shared<Storage>();
                temp->push_back(track, params);
                storage_ = std::move(temp);
            }
            is_shareable = true;
        }

        /*
         * Removes the front track in our tracklist.
         * Throws std::out_of_range() if playlist is empty.
         */
        void pop_front()
        {
            if (!storage_ || storage_->track_list_.empty())
                throw std::out_of_range("pop_front, playlist empty");

            detach();
            storage_->pop_front();
            is_shareable = true;
        }

        /**
         * Returns a const reference to the front track in our tracklist.
         * Throws std::out_of_range() if tracklist is empty.
         */
        std::pair<const T &, const P &> front() const
        {
            if (!storage_ || storage_->track_list_.empty()) {
                throw std::out_of_range("front, playlist empty");
            }

            auto &entry = storage_->track_list_.front();
            return {entry.registry_iter_->first, entry.params_};
        }

        /**
         * Removes occurences of `track` from our tracklist.
         * Provides a strong exception safety, if map.find() throws.
         * If playlist doesn't contain `track` function throws
         * `std::invalid_argument`
         */
        void remove(const T &track)
        {
            if (!storage_ || !storage_->is_track_present(track))
                throw std::invalid_argument("remove, unknown track");

            if (storage_.use_count() == 1) {
                auto map_it = storage_->tracks_storage_.find(track);
                storage_->remove(map_it);
            } else {
                auto temp = std::make_shared<Storage>(*storage_);
                auto map_it = temp->tracks_storage_.find(track);
                temp->remove(map_it);

                storage_ = std::move(temp);
            }

            is_shareable = true;
        }

        /**
         * Clears the whole playlist, and all of storage containers.
         * We use the assumption that we treat nullptr as empty playlist.
         */
        void clear() noexcept
        {
            storage_.reset();
            is_shareable = true;
        }

        /* Returns size of list of tracks. */
        size_t size() const noexcept
        {
            return storage_ ? storage_->track_list_.size() : 0;
        }

        /* Returns a const reference to the particular position in playlist
         * pointed by `it` */
        const std::pair<const T &, const P &>
        play(const play_iterator &it) const noexcept
        {
            auto list_iter = it.current_;
            auto map_iter = list_iter->registry_iter_;

            return {map_iter->first, list_iter->params_};
        }

        /* Returns a const reference to the track pointed by `it`, with its
         * number of occurences */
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
            if (storage_.use_count() == 1) {
                /* We set is_sherable inside this `if` and not above because
                 * detach might throw an error*/
                is_shareable = false;
                return it.current_->params_;
            }

            auto dist =
                std::distance(storage_->track_list_.begin(), it.current_);
            detach();

            /* Now we can safely set `is_sherable` to false */
            is_shareable = false;
            auto new_it = storage_->track_list_.begin();
            std::advance(new_it, dist);

            return new_it->params_;
        }

        /* Returns const reference to params */
        const P &params(const play_iterator &it) const noexcept
        {
            return it.current_->params_;
        }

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
            if (storage_.use_count() > 1)
                storage_ = std::make_shared<Storage>(*storage_);
        }
    };

} /* Namespace cxx. */

#endif