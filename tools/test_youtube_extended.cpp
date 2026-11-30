#include "../projects/media/online/YoutubeExtended.hpp"
#include <cassert>
int main() {
    using cards::youtube_extended::videoId;
    assert(videoId("https://www.youtube.com/watch?v=abcdefghijk") == "abcdefghijk");
    assert(videoId(" https://youtu.be/abcdefghijk?si=abc ") == "abcdefghijk");
    assert(videoId("https://music.youtube.com/watch?list=abc&v=abcdefghijk") == "abcdefghijk");
    assert(videoId("https://www.youtube.com/shorts/abcdefghijk") == "abcdefghijk");
    assert(videoId("id:abcdefghijk") == "abcdefghijk");
    assert(videoId("https://youtube.com.evil.example/watch?v=abcdefghijk").empty());
    assert(videoId("https://youtube.com/watch?v=abcdefghijkZ").empty());
    assert(videoId("https://youtube.com/watch?v=abc#abcdefghijk").empty());
    assert(videoId("cumbia nightcore").empty());
}
