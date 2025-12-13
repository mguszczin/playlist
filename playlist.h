#ifndef PLAYLIST_H
#define PLAYLIST_H

#include <iterator>
#include <list>
#include <map>
#include <memory>
#include <stdexcept>
#include <utility>

/// cow, testy, wszystko
/// nothig is left

namespace cxx {

    /* Forward declaration of playlist, will be used in iterators */
    template <typename T, typename P> class playlist;

    namespace detail {
        /* Forward declarations*/
        template <typename T, typename P> struct TrackMetaData;
        template <typename T, typename P> struct PlaylistEntry;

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
        template <typename T, typename P>
        using TrackMap = std::map<T, TrackMetaData<T, P>>;

        template <typename T, typename P>
        using TrackMapIter = typename TrackMap<T, P>::iterator;
        /*
         * List for sorted tracks
         * - Purpose: Maintains a custom order of T
         * - Content: Stores *iterators* pointing back to the TrackMap.
         * (insertion is in push_back)
         * - Allows us to insert a track into the middle of the sorted order
         * or remove it in O(1) time (given an iterator) without shifting the
         * rest
         */
        template <typename T, typename P>
        using SortedTrackList = std::list<TrackMapIter<T, P>>;

        template <typename T, typename P>
        using SortedTrackIter = typename SortedTrackList<T, P>::iterator;

        /*
         * List for queue of tracks
         * - Type: std::list<PlaylistEntry>
         * - Purpose: Represents the actual sequence of tracks the user is
         * listening to.
         * - Content: Stores 'PlaylistEntry' objects which link back to the
         * TrackMap and hold playback-specific params.
         */
        template <typename T, typename P>
        using PlaylistList = std::list<PlaylistEntry<T, P>>;

        template <typename T, typename P>
        using PlaylistIter = typename PlaylistList<T, P>::iterator;

        /* Used to represent single playlist entry in playlist queue*/
        template <typename T, typename P> struct PlaylistEntry {
            /*
             * Connects this list position to the central 'tracks_storage_'.
             * Allows access to metadata (Title, Artist) without data
             * duplication and ensures we can track which library item this
             * entry represents.
             */
            TrackMapIter<T, P> registry_iter_;

            /* Parameter for our playlist entry */
            P params_;
        };

        template <typename T, typename P> struct TrackMetaData {
            /* Stores an iterator to our node in the sorted list; used for O(1)
             * removal. */
            SortedTrackIter<T, P> sorted_iter_;

            /* Registry of every position in the playlist queue where this track
             * (T) appears. */
            std::list<PlaylistIter<T, P>> positions_;
        };

        template <typename T, typename P> struct Storage {
            TrackMap<T, P> tracks_storage_;
            SortedTrackList<T, P> sorted_tracks_;
            PlaylistList<T, P> track_list_;

            Storage() = default;

            Storage(const Storage &other)
            {
                for (const PlaylistEntry<T, P> &old_entry : other.track_list_) {
                    const T &track_val = old_entry.registry_iter_->first;
                    const P &params = old_entry.params_;

                    push_back(track_val, params);
                }
            }

            void push_back(const T &track, const P &params)
            {
                auto [map_iterator, was_inserted] =
                    tracks_storage_.try_emplace(track);
                bool added_to_sorted = false;

                try {
                    if (was_inserted) {
                        auto next_map_it = std::next(map_iterator);
                        auto insert_pos =
                            (next_map_it == tracks_storage_.end())
                                ? sorted_tracks_.end()
                                : next_map_it->second.sorted_iter_;

                        auto new_it =
                            sorted_tracks_.insert(insert_pos, map_iterator);
                        map_iterator->second.sorted_iter_ = new_it;

                        added_to_sorted = true;
                    }

                    track_list_.push_back({map_iterator, params});
                    auto new_queue_it = std::prev(track_list_.end());
                    try {
                        map_iterator->second.positions_.push_back(new_queue_it);
                    } catch (...) {
                        track_list_.pop_back();
                        throw;
                    }

                } catch (...) {
                    if (was_inserted) {
                        if (added_to_sorted) {
                            sorted_tracks_.erase(
                                map_iterator->second.sorted_iter_);
                        }
                        tracks_storage_.erase(map_iterator);
                    }
                    throw;
                }
            }

            void pop_front() noexcept
            {
                PlaylistEntry<T, P> &entry = track_list_.front();
                auto map_it = entry.registry_iter_;

                map_it->second.positions_.pop_front();

                if (map_it->second.positions_.empty()) {
                    sorted_tracks_.erase(map_it->second.sorted_iter_);
                    tracks_storage_.erase(map_it);
                }

                track_list_.pop_front();
            }

            bool has_track(const T &track) const
            {
                return tracks_storage_.find(track) != tracks_storage_.end();
            }

            void remove(TrackMapIter<T, P> map_it) noexcept
            {
                for (auto track_it : map_it->second.positions_) {
                    track_list_.erase(track_it);
                }

                sorted_tracks_.erase(map_it->second.sorted_iter_);
                tracks_storage_.erase(map_it);
            }

            void clear() noexcept
            {
                track_list_.clear();
                sorted_tracks_.clear();
                tracks_storage_.clear();
            }
        };

        template <typename IteratorType> class PlaylistIteratorWrapper {
            template <typename T, typename P> friend class cxx::playlist;

          private:
            IteratorType current_;

            explicit PlaylistIteratorWrapper(IteratorType iter) : current_(iter)
            {}

          public:
            PlaylistIteratorWrapper() = default;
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

            PlaylistIteratorWrapper &operator++()
            {
                ++current_;
                return *this;
            }
            PlaylistIteratorWrapper operator++(int)
            {
                PlaylistIteratorWrapper temp = *this;
                ++(*this);
                return temp;
            }
        };
    } // namespace detail

    template <typename T, typename P> class playlist {
      private:
        std::shared_ptr<detail::Storage<T, P>> storage_;
        bool is_shareable = true;

        void detach()
        {
            if (!storage_)
                storage_ = std::make_shared<detail::Storage<T, P>>();
            else if (!storage_.unique())
                storage_ = std::make_shared<detail::Storage<T, P>>(*storage_);
        }

      public:
        playlist() : storage_(std::make_shared<detail::Storage<T, P>>()) {}

        playlist(const playlist &other)
        {
            if (!other.storage_) {
                storage_ = std::make_shared<detail::Storage<T, P>>();
                return;
            }

            if (other.is_shareable)
                storage_ = other.storage_;
            else
                storage_ =
                    std::make_shared<detail::Storage<T, P>>(*other.storage_);
        }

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
            if (!storage_->has_track(track))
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

        using sorted_iterator =
            detail::PlaylistIteratorWrapper<detail::SortedTrackIter<T, P>>;

        sorted_iterator sorted_begin() const noexcept
        {
            return sorted_iterator(storage_->sorted_tracks_.begin());
        }

        sorted_iterator sorted_end() const noexcept
        {
            return sorted_iterator(storage_->sorted_tracks_.end());
        }

        using play_iterator =
            detail::PlaylistIteratorWrapper<detail::PlaylistIter<T, P>>;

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

} // namespace cxx

#endif