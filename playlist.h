#ifndef PLAYLIST_H
#define PLAYLIST_H

#include <iterator>
#include <list>
#include <map>
#include <memory>
#include <stdexcept>
#include <utility>


/// to do
/// 2.put the storage and pointer class outside
/// 3.improve cow, especially params

/// tommorow - discord tests, exception safety + writing comments, ensuring nothig is left

namespace cxx {

    template <typename T, typename P> class playlist {
      private:
        /* Forward declarations*/
        struct TrackMetaData;
        struct PlaylistEntry;

        /*
         * We use std::map or std::list because iterators
         * to elements remain valid even if other elements are added or removed.
         * This "Iterator Stability" is the foundation of this architecture.
         */

        /*
         * PRIMARY STORAGE (The Owner)
         * - Type: std::map<T, TrackMetaData>
         * - Purpose: Owns the actual memory for the track metadata.
         * - Why Map?: Provides O(log N) lookup by ID (type T) and ensures that
         * pointers/iterators to these elements remain valid forever,
         * even as other tracks are added or deleted.
         */
        using TrackMap = std::map<T, TrackMetaData>;
        using TrackMapIter = typename TrackMap::iterator;

        /*
         * List for sorted tracks
         * - Purpose: Maintains a custom order of T
         * - Content: Stores *iterators* pointing back to the TrackMap.
         * (insertion is in push_back)
         * - Allows us to insert a track into the middle of the sorted order
         * or remove it in O(1) time (given an iterator) without shifting the
         * rest
         */
        using SortedTrackList = std::list<TrackMapIter>;
        using SortedTrackIter = typename SortedTrackList::iterator;

        /*
         * List for queue of tracks
         * - Type: std::list<PlaylistEntry>
         * - Purpose: Represents the actual sequence of tracks the user is
         * listening to.
         * - Content: Stores 'PlaylistEntry' objects which link back to the
         * TrackMap and hold playback-specific params.
         */
        using PlaylistList = std::list<PlaylistEntry>;
        using PlaylistIter = typename PlaylistList::iterator;

        struct PlaylistEntry {
            /*
             * Connects this list position to the central 'tracks_storage_'.
             * Allows access to metadata (Title, Artist) without data
             * duplication and ensures we can track which library item this
             * entry represents.
             */
            TrackMapIter registry_iter_;

            /* Parameter for our playlist entry */
            P params_;
        };

        struct TrackMetaData {
            /* Stores an iterator to our node in the sorted list; used for O(1)
             * removal. */
            SortedTrackIter sorted_iter_;

            /* Registry of every position in the playlist queue where this track
             * (T) appears. */
            std::list<PlaylistIter> positions_;
        };

        struct Storage {
            TrackMap tracks_storage_;
            SortedTrackList sorted_tracks_;
            PlaylistList track_list_;

            Storage() = default;

            Storage(const Storage &other)
            {
                for (const PlaylistEntry &old_entry : other.track_list_) {
                    const T &track_val = old_entry.registry_iter_->first;
                    const P &params = old_entry.params_;

                    push_back(track_val, params);
                }
            }

            void push_back(const T &track, const P &params)
            {
                auto [map_iterator, was_inserted] =
                    tracks_storage_.try_emplace(track);

                if (was_inserted) {
                    auto next_map_it = std::next(map_iterator);
                    auto insert_pos = (next_map_it == tracks_storage_.end())
                                          ? sorted_tracks_.end()
                                          : next_map_it->second.sorted_iter_;

                    auto new_it =
                        sorted_tracks_.insert(insert_pos, map_iterator);
                    map_iterator->second.sorted_iter_ = new_it;
                }

                track_list_.push_back({map_iterator, params});
                auto new_queue_it = std::prev(track_list_.end());
                map_iterator->second.positions_.push_back(new_queue_it);
            }

            void pop_front()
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

            void remove(const T &track)
            {
                auto map_it = tracks_storage_.find(track);
                if (map_it == tracks_storage_.end())
                    throw std::invalid_argument("remove, unknown track");

                for (auto track_it : map_it->second.positions_) {
                    track_list_.erase(track_it);
                }

                sorted_tracks_.erase(map_it->second.sorted_iter_);
                tracks_storage_.erase(map_it);
            }

            void clear()
            {
                track_list_.clear();
                sorted_tracks_.clear();
                tracks_storage_.clear();
            }
        };

        std::shared_ptr<Storage> storage_;

        void detach()
        {
            if (!storage_.unique()) {
                storage_ = std::make_shared<Storage>(*storage_);
            }
        }

      public:
        playlist() : storage_(std::make_shared<Storage>()) {}
        playlist(const playlist &other) noexcept : storage_(other.storage_) {}
        playlist(playlist &&other) noexcept
            : storage_(std::move(other.storage_))
        {
            other.storage_ = std::make_shared<Storage>();
        }

        playlist &operator=(playlist other) noexcept
        {
            std::swap(storage_, other.storage_);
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

        std::pair<const T &, P &> front()
        {
            if (storage_->track_list_.empty()) {
                throw std::out_of_range("front, playlist empty");
            }

            detach();
            auto &entry = storage_->track_list_.front();
            return {entry.registry_iter_->first, entry.params_};
        }

        void remove(const T &track)
        {
            detach();
            storage_->remove(track);
        }

        void clear()
        {
            detach();
            storage_->clear();
        }

        size_t size() const noexcept { return storage_->track_list_.size(); }

        class play_iterator {
            friend class playlist<T, P>;

          private:
            PlaylistIter current_;

            explicit play_iterator(PlaylistIter iter) : current_(iter) {}
            play_iterator() = default;

          public:
            play_iterator &operator=(const play_iterator &other) = default;

            bool operator==(const play_iterator &other) const
            {
                return current_ == other.current_;
            }
            bool operator!=(const play_iterator &other) const
            {
                return current_ != other.current_;
            }

            play_iterator &operator++()
            {
                ++current_;
                return *this;
            }
            play_iterator operator++(int)
            {
                play_iterator temp = *this;
                ++(*this);
                return temp;
            }
        };

        play_iterator play_begin() const
        {
            return play_iterator(storage_->track_list_.begin());
        }
        play_iterator play_end() const
        {
            return play_iterator(storage_->track_list_.end());
        }

        class sorted_iterator {
            friend class playlist<T, P>;

          private:
            SortedTrackIter current_;

            explicit sorted_iterator(SortedTrackIter iter) noexcept
                : current_(iter)
            {}
            sorted_iterator() = default;

          public:
            sorted_iterator &operator=(const sorted_iterator &other) = default;

            bool operator==(const sorted_iterator &other) const noexcept
            {
                return current_ == other.current_;
            }
            bool operator!=(const sorted_iterator &other) const noexcept
            {
                return current_ != other.current_;
            }

            sorted_iterator &operator++() noexcept
            {
                ++current_;
                return *this;
            }
            sorted_iterator operator++(int) noexcept
            {
                sorted_iterator temp = *this;
                ++(*this);
                return temp;
            }

            const TrackMetaData &operator*() const noexcept
            {
                return **current_;
            }
            const TrackMetaData *operator->() const noexcept
            {
                return &(**current_);
            }
        };

        sorted_iterator sorted_begin() const noexcept
        {
            return sorted_iterator(storage_->sorted_tracks_.begin());
        }

        sorted_iterator sorted_end() const noexcept
        {
            return sorted_iterator(storage_->sorted_tracks_.end());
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

        P &params(const play_iterator &it)
        {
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

} // namespace cxx

#endif