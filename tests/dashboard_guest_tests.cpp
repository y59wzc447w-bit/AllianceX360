#include "../src/dashboard_guest.hpp"
#include <cassert>
#include <vector>
int main(){
 using namespace alliance::dashboard;
 GuestDashboard d;
 d.handle(Input::Right);assert(d.section()==Section::Games); // inert before boot
 d.boot();assert(d.booted());
 d.handleButtonState(0x0008);assert(d.section()==Section::Social);
 d.handleButtonState(0x0008);assert(d.section()==Section::Social); // no repeat while held
 d.handleButtonState(0);d.handleButtonState(0x0008);assert(d.section()==Section::Music);
 d.handleButtonState(0);d.handleButtonState(0x2000);assert(!d.gameFocused());
 d.handle(Input::Left);assert(d.section()==Section::Social);
 d.handle(Input::Left);assert(d.section()==Section::Games);
 d.setLibraryCount(3);d.handle(Input::Down);assert(d.selection()==1);
 d.handle(Input::Down);assert(d.selection()==2);d.handle(Input::Down);assert(d.selection()==2);
 d.handle(Input::Confirm);assert(d.gameFocused());d.handle(Input::Back);assert(!d.gameFocused());
 std::vector<GuestDashboard::Pixel> frame;d.renderInto(frame);
 assert(frame.size()==size_t(GuestDashboard::Width)*GuestDashboard::Height);
 assert(frame[0]!=frame[size_t(GuestDashboard::Width)*116]);
 auto second=d.render();assert(second.size()==frame.size());
}
