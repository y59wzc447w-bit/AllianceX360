#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace alliance::kernel {
enum class ThreadState : uint8_t { Ready, Running, Waiting, Suspended, Terminated };
enum class WaitReason:uint8_t{None,Event,Semaphore,Mutex,Timer};
enum class ObjectType:uint8_t{Event,Semaphore,Mutex};
struct KernelObject{uint32_t handle=0;ObjectType type=ObjectType::Event;bool signaled=false;uint32_t count=0,maximum=0,owner=0;};
struct PpcContext {
 std::array<uint64_t,32> gpr{};
 std::array<double,32> fpr{};
 uint32_t pc=0,lr=0,ctr=0,cr=0,xer=0,fpscr=0;
};
struct Thread {
 uint32_t id=0,priority=0;
 ThreadState state=ThreadState::Ready,suspendedFrom=ThreadState::Ready;
 PpcContext context{};
 uint32_t waitHandle=0,waitTicks=0; bool waitTimedOut=false;
};
class Scheduler {
 std::vector<Thread> threads_;
 std::vector<KernelObject> objects_;
 uint32_t nextId_=1,currentId_=0,lastScheduledId_=0,nextHandle_=0x100;
 Thread* find(uint32_t id){for(auto& t:threads_)if(t.id==id)return &t;return nullptr;}
 KernelObject* object(uint32_t h){for(auto&o:objects_)if(o.handle==h)return &o;return nullptr;}
 bool pendingWait(const Thread& t)const{return t.state==ThreadState::Waiting||(t.state==ThreadState::Suspended&&t.suspendedFrom==ThreadState::Waiting);}
 uint32_t allocateHandle(){for(uint64_t attempts=0;attempts<0xFFFFFF00ull;++attempts){uint32_t candidate=nextHandle_++;if(nextHandle_==0)nextHandle_=0x100;if(candidate<0x100||object(candidate))continue;return candidate;}return 0;}
public:
 Thread* thread(uint32_t id){return find(id);}

 uint32_t create(uint32_t priority,const PpcContext& initial={}){
  if(nextId_==0)return 0;
  Thread t{};t.id=nextId_++;t.priority=priority;t.context=initial;t.state=ThreadState::Ready;
  try{threads_.push_back(t);}catch(...){return 0;}return t.id;
 }
 bool suspend(uint32_t id){auto*t=find(id);if(!t||t->state==ThreadState::Terminated||t->state==ThreadState::Suspended)return false;t->suspendedFrom=t->state;t->state=ThreadState::Suspended;if(currentId_==id)currentId_=0;return true;}
 bool resume(uint32_t id){auto*t=find(id);if(!t||t->state!=ThreadState::Suspended)return false;t->state=(t->suspendedFrom==ThreadState::Running)?ThreadState::Ready:t->suspendedFrom;t->suspendedFrom=ThreadState::Ready;return true;}
 bool terminate(uint32_t id){auto*t=find(id);if(!t||t->state==ThreadState::Terminated)return false;t->state=ThreadState::Terminated;t->waitHandle=0;t->waitTicks=0;for(auto&o:objects_)if(o.type==ObjectType::Mutex&&o.owner==id){o.owner=0;if(auto*next=oldestWaiter(o.handle)){o.owner=next->id;wake(*next);}}if(currentId_==id)currentId_=0;return true;}
 Thread* schedule(){
  uint32_t previous=lastScheduledId_;if(auto*cur=find(currentId_);cur&&cur->state==ThreadState::Running)cur->state=ThreadState::Ready;
  uint32_t bestPriority=UINT32_MAX;for(auto&t:threads_)if(t.state==ThreadState::Ready)bestPriority=std::min(bestPriority,t.priority);
  Thread*best=nullptr;for(auto&t:threads_)if(t.state==ThreadState::Ready&&t.priority==bestPriority&&t.id>previous&&(!best||t.id<best->id))best=&t;
  if(!best)for(auto&t:threads_)if(t.state==ThreadState::Ready&&t.priority==bestPriority&&(!best||t.id<best->id))best=&t;
  if(best){best->state=ThreadState::Running;currentId_=best->id;lastScheduledId_=best->id;}else currentId_=0;return best;
 }
 Thread* current(){return find(currentId_);}
 size_t count()const{return threads_.size();}
 size_t liveCount()const{size_t n=0;for(auto&t:threads_)if(t.state!=ThreadState::Terminated)++n;return n;}
 bool setPriority(uint32_t id,uint32_t p){auto*t=find(id);if(!t||t->state==ThreadState::Terminated)return false;t->priority=p;return true;}
 uint32_t createEvent(bool initial=false){KernelObject o{};o.handle=allocateHandle();if(!o.handle)return 0;o.type=ObjectType::Event;o.signaled=initial;try{objects_.push_back(o);}catch(...){return 0;}return o.handle;}
 uint32_t createSemaphore(uint32_t initial,uint32_t maximum){if(!maximum||initial>maximum)return 0;KernelObject o{};o.handle=allocateHandle();if(!o.handle)return 0;o.type=ObjectType::Semaphore;o.count=initial;o.maximum=maximum;try{objects_.push_back(o);}catch(...){return 0;}return o.handle;}
 uint32_t createMutex(uint32_t owner=0){if(owner&&(!find(owner)||find(owner)->state==ThreadState::Terminated))return 0;KernelObject o{};o.handle=allocateHandle();if(!o.handle)return 0;o.type=ObjectType::Mutex;o.owner=owner;try{objects_.push_back(o);}catch(...){return 0;}return o.handle;}
 void wake(Thread& t,bool timeout=false){if(t.state==ThreadState::Suspended&&t.suspendedFrom==ThreadState::Waiting)t.suspendedFrom=ThreadState::Ready;else t.state=ThreadState::Ready;t.waitTimedOut=timeout;t.waitHandle=0;t.waitTicks=0;} Thread* oldestWaiter(uint32_t h){Thread*best=nullptr;for(auto&t:threads_)if(pendingWait(t)&&t.waitHandle==h&&(!best||t.id<best->id))best=&t;return best;} bool signal(uint32_t h){auto*o=object(h);if(!o)return false;if(o->type==ObjectType::Event){o->signaled=true;for(auto&t:threads_)if(pendingWait(t)&&t.waitHandle==h)wake(t);return true;}if(o->type==ObjectType::Semaphore){if(o->count>=o->maximum)return false;++o->count;if(auto*t=oldestWaiter(h)){--o->count;wake(*t);}return true;}return false;}
 bool resetEvent(uint32_t h){auto*o=object(h);if(!o||o->type!=ObjectType::Event)return false;o->signaled=false;return true;}
 bool wait(uint32_t h,uint32_t tid,uint32_t timeoutTicks=0){auto*o=object(h);auto*t=find(tid);if(!o||!t||t->state==ThreadState::Terminated||t->state==ThreadState::Suspended||pendingWait(*t))return false;t->waitTimedOut=false;if(o->type==ObjectType::Event&&o->signaled)return true;if(o->type==ObjectType::Semaphore&&o->count){--o->count;return true;}if(o->type==ObjectType::Mutex&&(!o->owner||o->owner==tid)){o->owner=tid;return true;}if(timeoutTicks==0)return false;t->state=ThreadState::Waiting;t->waitHandle=h;t->waitTicks=timeoutTicks;t->waitTimedOut=false;if(currentId_==tid)currentId_=0;return false;} void tick(uint32_t ticks=1){for(uint32_t n=0;n<ticks;++n)for(auto&t:threads_)if(pendingWait(t)&&t.waitTicks!=UINT32_MAX){if(t.waitTicks>0)--t.waitTicks;if(t.waitTicks==0)wake(t,true);}} bool waitTimedOut(uint32_t tid)const{for(const auto&t:threads_)if(t.id==tid)return t.waitTimedOut;return false;}
 bool releaseMutex(uint32_t h,uint32_t tid){auto*o=object(h);if(!o||o->type!=ObjectType::Mutex||o->owner!=tid)return false;o->owner=0;if(auto*t=oldestWaiter(h)){o->owner=t->id;wake(*t);}return true;}
 bool closeObject(uint32_t h){for(auto&t:threads_)if(pendingWait(t)&&t.waitHandle==h)wake(t,true);auto it=std::find_if(objects_.begin(),objects_.end(),[&](const KernelObject&o){return o.handle==h;});if(it==objects_.end())return false;objects_.erase(it);return true;}
};
}
