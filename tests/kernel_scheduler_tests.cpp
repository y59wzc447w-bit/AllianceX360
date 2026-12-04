#include "../src/kernel_scheduler.hpp"
#include <cstdlib>
#include <iostream>

using namespace alliance::kernel;
static void check(bool ok,const char* name){if(!ok){std::cerr<<"FAIL: "<<name<<"\n";std::exit(1);}}
int main(){
  {
    Scheduler s; auto a=s.create(5),b=s.create(1),c=s.create(1);
    check(a&&b&&c,"create threads");
    check(s.schedule()->id==b,"highest priority first");
    check(s.schedule()->id==c,"round robin among equal priorities");
    check(s.schedule()->id==b,"round robin wraps");
  }
  {
    Scheduler s; auto a=s.create(1), b=s.create(1), c=s.create(1);
    auto e=s.createEvent(false);
    check(a&&b&&c&&e,"create threads and event for blocked round robin");
    check(s.schedule()->id==a,"round robin starts at first thread");
    check(s.schedule()->id==b,"round robin advances to second thread");
    check(!s.wait(e,b,5),"currently scheduled thread blocks");
    check(s.schedule()->id==c,"blocking preserves round-robin position");
  }
  {
    Scheduler s; auto e=s.createEvent(false); auto t=s.create(1);
    check(e&&t,"create event and thread");
    check(!s.wait(e,t,20),"unsignaled event blocks");
    check(s.thread(t)->state==ThreadState::Waiting,"thread enters wait");
    check(s.suspend(t),"suspend waiting thread");
    check(s.resume(t),"resume waiting thread");
    check(s.thread(t)->state==ThreadState::Waiting,"resume restores waiting state");
    check(s.suspend(t),"suspend waiter a second time");
    check(s.signal(e),"signal event while waiter is suspended");
    check(s.thread(t)->state==ThreadState::Suspended,"signaled suspended waiter remains suspended");
    check(s.resume(t),"resume signaled waiter");
    check(s.thread(t)->state==ThreadState::Ready,"signaled waiter becomes ready on resume");
    check(s.wait(e,t),"manual-reset event remains signaled");
    check(s.resetEvent(e),"reset event");
    check(!s.wait(e,t),"reset event blocks again without timeout");
  }
  {
    Scheduler s; auto e=s.createEvent(false); auto t=s.create(1);
    check(!s.wait(e,t,2),"timed wait blocks");
    check(!s.wait(e,t,3),"nested wait is rejected");
    s.tick(1);
    check(s.thread(t)->state==ThreadState::Waiting,"wait remains pending before deadline");
    s.tick(1);
    check(s.thread(t)->state==ThreadState::Ready,"wait timeout wakes thread");
    check(s.waitTimedOut(t),"timeout result is observable");
    check(s.wait(e,t,1)==false,"new wait can start after timeout");
    check(!s.waitTimedOut(t),"new wait clears stale timeout result");
  }
  {
    Scheduler s; auto e=s.createEvent(false); auto t=s.create(1);
    check(!s.wait(e,t,1),"suspended timeout begins");
    check(s.suspend(t),"suspend timed waiter");
    s.tick(1);
    check(s.thread(t)->state==ThreadState::Suspended,"timeout does not run suspended thread");
    check(s.waitTimedOut(t),"timeout is recorded while suspended");
    check(s.resume(t),"resume timed-out waiter");
    check(s.thread(t)->state==ThreadState::Ready,"timed-out waiter becomes ready after resume");
  }
  {
    Scheduler s; auto sem=s.createSemaphore(0,2); auto t=s.create(1);
    check(sem&&t,"create semaphore and thread");
    check(!s.wait(sem,t,5),"empty semaphore blocks");
    check(s.signal(sem),"release semaphore");
    check(s.thread(t)->state==ThreadState::Ready,"semaphore wakes waiter");
  }
  {
    Scheduler s; auto owner=s.create(1),waiter=s.create(1);
    auto m=s.createMutex(owner);
    check(m&&owner&&waiter,"create mutex participants");
    check(!s.wait(m,waiter,10),"contended mutex blocks");
    check(s.terminate(owner),"terminate mutex owner");
    check(s.thread(waiter)->state==ThreadState::Ready,"owner termination wakes waiter");
    check(s.releaseMutex(m,waiter),"ownership transfers to waiter");
  }
  {
    Scheduler s; auto owner=s.create(1),waiter=s.create(1);
    auto m=s.createMutex(owner);
    check(!s.wait(m,waiter,10),"wait on owned mutex");
    check(s.releaseMutex(m,owner),"release mutex");
    check(s.thread(waiter)->state==ThreadState::Ready,"release wakes waiter");
    check(s.terminate(waiter),"terminate waiter");
    check(!s.releaseMutex(m,waiter),"terminated thread cannot release mutex");
  }
  std::cout<<"Scheduler regression tests passed\n";
}
