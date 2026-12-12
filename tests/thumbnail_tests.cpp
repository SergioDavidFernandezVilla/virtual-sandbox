#include "editor/Thumbnail.hpp"
#include "TestDirectory.hpp"
using namespace vsb;
int main() {
    ThumbnailUse old, recent, empty;
    old.touch(1,1);
    old.touch(2,2);
    recent.touch(0,3);
    old.complete(1);
    test::check(!old.available() && !old.olderThan(&recent),"second frame still reading");
    old.complete(2);
    test::check(old.available() && old.olderThan(&recent),"oldest after both fences");
    test::check(empty.olderThan(&old) && !recent.olderThan(&old),"prefer unused slot");
    old.touch(1,4);
    test::check(!old.olderThan(nullptr),"in flight cannot be reused");
}
