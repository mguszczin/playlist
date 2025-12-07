#ifndef PLAYLIST_H
#define PLAYLIST_H

namespace cxx {
    template <typename T, typename P> class playlist {
    public:
        playlist();
        playlist(playlist const &);
        playlist(playlist &&);

        ~playlist();

        playlist & operator=(playlist);

        void push_back(T const &track, P const &params);

        void pop_front();

        const std::pair<T const &, P const &> front();

        void remove(T const &track);

        void clear();

        size_t size();

        const std::pair<T const &, P const &> play(play_iterator const &it);

        const std::pair<T const &, size_t> pay(sorted_iterator const &it);

        P & params(play_iterator const &it);
        const P & params(play_iterator const &it) const;

        class play_iterator {
            play_iterator& operator=(const play_iterator& it);
            bool operator==(const play_iterator& it);
            bool operator!=(const play_iterator& it) {
                return !(self == it);
            }
            play_iterator& operator++(); // prefixowy
            play_iterator operator++(int); // postfixowy

            
        };

        class sorted_iterator {
            sorted_iterator& operator=(const sorted_iterator& it);
            bool operator==(const sorted_iterator& it);
            bool operator!=(const sorted_iterator& it) {
                return !(self == it);
            }
            sorted_iterator& operator++(); // prefixowy
            sorted_iterator operator++(int); // postfixowy
        };

        play_iterator play_begin() {

        }
        play_iterator play_end() {
            
        }
        sorted_iterator sorted_begin() {
            
        }
        sorted_iterator sorted_begin() {
            
        }
    private:
        
    };
}


#endif