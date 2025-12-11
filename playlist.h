#ifndef PLAYLIST_H
#define PLAYLIST_H

#include <memory>
#include <map>
#include <list>
#include <utility>
#include <stdexcept>
#include <iterator>

namespace cxx {

template <typename T, typename P>
class playlist {

    struct track_info;
    struct playlist_entry;

    using map_t           = std::map<T, track_info>;
    using sorted_list_t   = std::list<T>;
    using list_t          = std::list<playlist_entry>;
    
    using map_iter       = typename map_t::iterator;
    using queue_iterator     = typename list_t::iterator;
    using sorted_position     = typename sorted_list_t::iterator;

    using tracklist_position = std::list<queue_iterator>;

    struct playlist_entry {
        map_iter registry_it;
        P params;
    };

    struct track_info {
        sorted_position sorted_pos;
        tracklist_position positions;
    };

    struct Storage {
            map_t tracks_storage_;
            sorted_list_t sorted_tracks_;
            list_t track_list_;

            Storage() = default;

            Storage(const Storage& other)
            {
                for (const auto& old_entry : other.track_list_) {
                    const T& track_val = old_entry.map_it->first;
                    const P& params = old_entry.params;

                    push_back(track_val, params);
                }
            }

            void push_back(const T& track, const P& params)
            {
                auto [map_iterator, was_inserted] = tracks_storage_.try_emplace(track);

                if (was_inserted) {
                    auto next_map_it = std::next(map_iterator);
                    sorted_position insert_pos = (next_map_it == tracks_storage_.end()) 
                        ? sorted_tracks_.end() 
                        : next_map_it->second.sorted_pos;
                    
                    auto new_sorted_it = sorted_tracks_.insert(insert_pos, &map_iterator->first);
                    map_iterator->second.sorted_pos = new_sorted_it;
                }

                track_list.push_back({ map_iterator, params });
                auto new_queue_it = std::prev(track_list.end());

                map_iterator->second.positions.push_back(new_queue_it);
                
            }

            void pop_front() {
                auto& entry = track_list.front();
                auto map_it = entry.map_it;
                
                map_it->second.positions.pop_front();

                if (map_it->second.positions.empty()) {
                    sorted_tracks_.erase(map_it->second.sorted_pos);
                    tracks_storage_.erase(map_it);
                }
                track_list.pop_front();
        }

            void remove(const T& track) {
                auto map_it = tracks_storage_.find(track);
                if (map_it == tracks_storage_.end()) throw std::invalid_argument("not found");

                for (auto q_it : map_it->second.positions) {
                    track_list.erase(q_it);
                }

                sorted_tracks_.erase(map_it->second.sorted_pos);
                tracks_storage_.erase(map_it);
            }
    };

    std::shared_ptr<Storage> data;

    void detach() {
        if (data && data.use_count() > 1) {
            data = std::make_shared<Storage>(*data);
        }
    }

public:

    class play_iterator {
        public:
            using iterator_category = std::forward_iterator_tag;
            using value_type        = std::pair<const T&, const P&>;
            using difference_type   = std::ptrdiff_t;
            using pointer           = void;
            using reference         = void;

        private:
            typename list_type::const_iterator it;

            friend class playlist;
            explicit play_iterator(typename list_type::const_iterator it) : it(it) {}

        public:
            play_iterator() = default;
            play_iterator(const play_iterator&) = default;
            play_iterator& operator=(const play_iterator&) = default;

            bool operator==(const play_iterator& o) const noexcept { return it == o.it; }
            bool operator!=(const play_iterator& o) const noexcept { return it != o.it; }

            play_iterator& operator++() noexcept {
                ++it;
                return *this;
            }

            play_iterator operator++(int) noexcept {
                play_iterator tmp = *this;
                ++it;
                return tmp;
            }
    };

    class sorted_iterator {
        using map_iter = typename std::map<T, std::shared_ptr<const T>>::const_iterator;
        map_iter it;
        friend class playlist;
    public:
        sorted_iterator() = default;
        explicit sorted_iterator(map_iter it) : it(it) {}
        
        sorted_iterator& operator=(const sorted_iterator&) = default;
        bool operator==(const sorted_iterator& o) const { return it == o.it; }
        bool operator!=(const sorted_iterator& o) const { return it != o.it; }
        sorted_iterator& operator++() { ++it; return *this; }
        sorted_iterator operator++(int) { sorted_iterator tmp = *this; ++it; return tmp; }
    };

    playlist() : data(std::make_shared<Storage>()) {}
    playlist(const playlist& other) noexcept : data(other.data) {}
    playlist(playlist&& other) noexcept : data(std::move(other.data)) {
        other.data = std::make_shared<Storage>();
    }

    playlist& operator=(playlist other) noexcept {
        std::swap(data, other.data);
        return *this;
    }

    /* We must do in nlogn*/
    void push_back(const T& track, const P& params) {
        detach();
        auto it = data->registry.find(track);
        if (it == data->registry.end()) {
            it = data->registry.emplace(track, std::make_shared<const T>(track)).first;
        }
        data->sequence.emplace_back(it->second, params);
    }

    void pop_front() {
        if (data->sequence.empty()) throw std::out_of_range("playlist::pop_front");
        detach();
        data->sequence.pop_front();
    }

    const std::pair<const T&, const P&> front() {
        if (data->sequence.empty()) throw std::out_of_range("playlist::front");
        return {*(data->sequence.front().first), data->sequence.front().second};
    }

    void remove(const T& track) {
        detach();
        auto it_reg = data->registry.find(track);
        if (it_reg == data->registry.end()) throw std::invalid_argument("playlist::remove");

        auto& seq = data->sequence;
        bool removed = false;
        for (auto it = seq.begin(); it != seq.end(); ) {
            if (*(it->first) == track) {
                it = seq.erase(it);
                removed = true;
            } else {
                ++it;
            }
        }
        if (!removed) throw std::invalid_argument("playlist::remove");
        data->registry.erase(it_reg);
    }

    void clear() {
        detach();
        data->sequence.clear();
        data->registry.clear();
    }

    size_t size() const noexcept { return data->sequence.size(); }

    const std::pair<const T&, const P&> play(const play_iterator& it) const {
        return {*(it.it->first), it.it->second};
    }

    const std::pair<const T&, size_t> pay(const sorted_iterator& it) const {
        const T& track = it.it->first;
        size_t count = 0;
        for (const auto& item : data->sequence) {
            if (*(item.first) == track) count++;
        }
        return {track, count};
    }

    P& params(const play_iterator& it) {
        auto dist = std::distance(data->sequence.cbegin(), it.it);
        detach(); 
        auto new_it = data->sequence.begin();
        std::advance(new_it, dist);
        return new_it->second;
    }

    const P& params(const play_iterator& it) const {
        return it.it->second;
    }

    play_iterator play_begin() const { return play_iterator(data->sequence.begin()); }
    play_iterator play_end() const { return play_iterator(data->sequence.end()); }
    sorted_iterator sorted_begin() const { return sorted_iterator(data->registry.begin()); }
    sorted_iterator sorted_end() const { return sorted_iterator(data->registry.end()); }
};

} // namespace cxx

#endif