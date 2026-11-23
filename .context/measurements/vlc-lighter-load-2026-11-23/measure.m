#import <Foundation/Foundation.h>
#import <AppKit/AppKit.h>
#import <IOKit/IOKitLib.h>
#import <IOKit/ps/IOPowerSources.h>
#import <dlfcn.h>
#import <unistd.h>
#import <mach/mach_time.h>
#import <libproc.h>
#import <sys/resource.h>
#import <IOKit/pwr_mgt/IOPMLib.h>

static int targetPID;
static NSDictionary *gpu(void) {
 NSMutableDictionary *times=[NSMutableDictionary dictionary]; NSMutableArray *devices=[NSMutableArray array];
 io_iterator_t g=0; IOServiceGetMatchingServices(0,IOServiceMatching("IOAccelerator"),&g); io_object_t obj;
 while((obj=IOIteratorNext(g))) {
  NSDictionary *stats=CFBridgingRelease(IORegistryEntryCreateCFProperty(obj,CFSTR("PerformanceStatistics"),kCFAllocatorDefault,0));
  if(stats) [devices addObject:stats];
  io_iterator_t kids=0; IORegistryEntryGetChildIterator(obj,kIOServicePlane,&kids);io_object_t kid;
  while((kid=IOIteratorNext(kids))) {
   NSString *creator=CFBridgingRelease(IORegistryEntryCreateCFProperty(kid,CFSTR("IOUserClientCreator"),kCFAllocatorDefault,0));
   NSArray *usage=CFBridgingRelease(IORegistryEntryCreateCFProperty(kid,CFSTR("AppUsage"),kCFAllocatorDefault,0));
   if([creator isKindOfClass:NSString.class] && [creator hasPrefix:@"pid "] && [usage isKindOfClass:NSArray.class]) {
    NSString *pid=[[[creator substringFromIndex:4] componentsSeparatedByString:@","] firstObject];
    unsigned long long total=[times[pid] unsignedLongLongValue];
    for(NSDictionary *entry in usage) { if([entry isKindOfClass:NSDictionary.class]) total+=[entry[@"accumulatedGPUTime"] unsignedLongLongValue]; }
    times[pid]=@(total);
   }
   IOObjectRelease(kid);
  }
  IOObjectRelease(kids);IOObjectRelease(obj);
 }
 IOObjectRelease(g);
 struct rusage_info_v6 r={0};int result=proc_pid_rusage(targetPID,RUSAGE_INFO_V6,(rusage_info_t*)&r);
 CFDictionaryRef assertions=NULL;BOOL playing=NO; BOOL otherPlayerPlaying=NO;
 if(IOPMCopyAssertionsByProcess(&assertions)==kIOReturnSuccess) {
  NSArray *items=((__bridge NSDictionary*)assertions)[@(targetPID)];
  for(NSDictionary *item in items) if([item[@"AssertName"] isEqualToString:@"Player video playback"] && [item[@"AssertLevel"] intValue])playing=YES;
  NSDictionary *byPID=(__bridge NSDictionary*)assertions;
  for(NSNumber *pid in byPID) if(pid.intValue != targetPID) {
   for(NSDictionary *item in byPID[pid]) if([item[@"AssertName"] isEqualToString:@"Player video playback"] && [item[@"AssertLevel"] intValue]) otherPlayerPlaying=YES;
  }
  CFRelease(assertions);
 }
 BOOL onscreen=NO;NSDictionary *windowBounds=@{};
 NSArray *windows=CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionAll,kCGNullWindowID));
 for(NSDictionary*w in windows)if([w[(id)kCGWindowOwnerPID] intValue]==targetPID && [w[(id)kCGWindowIsOnscreen] boolValue]) {
  NSDictionary *bounds=w[(id)kCGWindowBounds];
  if([bounds[@"Width"] doubleValue]>=1200 && [bounds[@"Height"] doubleValue]>=800){onscreen=YES;windowBounds=bounds;}
 }
 CFTypeRef powerInfo=IOPSCopyPowerSourcesInfo();
 NSString *powerSource=powerInfo ? [(__bridge NSString*)IOPSGetProvidingPowerSourceType(powerInfo) copy] : @"unknown";
 if(powerInfo) CFRelease(powerInfo);
 NSRunningApplication*app=[NSRunningApplication runningApplicationWithProcessIdentifier:targetPID];
 mach_timebase_info_data_t timebase; mach_timebase_info(&timebase);
 return @{@"power_source":powerSource ?: @"unknown", @"other_player_playing":@(otherPlayerPlaying), @"fullscreen_onscreen":@(onscreen),@"window_bounds":windowBounds,@"app_active":@(app.active),@"timebase_numer":@(timebase.numer),@"timebase_denom":@(timebase.denom),@"pid":@(targetPID),@"process_gpu_ns":times,@"gpu_devices":devices,@"timestamp":@(NSProcessInfo.processInfo.systemUptime),@"player_playing":@(playing),@"cpu_valid":@(result==0),@"player_cpu_ticks":@(r.ri_user_time+r.ri_system_time),@"player_cpu_nj":@(r.ri_energy_nj)};
}
int main(int argc,char**argv) { @autoreleasepool {
 if(argc < 3) return 2; targetPID=atoi(argv[1]);
 void *lib=dlopen("/usr/lib/libIOReport.dylib",RTLD_NOW);
 CFDictionaryRef (*all)(uint64_t,uint64_t)=dlsym(lib,"IOReportCopyAllChannels");
 CFStringRef (*group)(CFDictionaryRef)=dlsym(lib,"IOReportChannelGetGroup");
 CFStringRef (*name)(CFDictionaryRef)=dlsym(lib,"IOReportChannelGetChannelName");
 CFStringRef (*unit)(CFDictionaryRef)=dlsym(lib,"IOReportChannelGetUnitLabel");
 void *(*subscribe)(void*,CFMutableDictionaryRef,CFMutableDictionaryRef*,uint64_t,CFTypeRef)=dlsym(lib,"IOReportCreateSubscription");
 CFDictionaryRef (*sample)(void*,CFMutableDictionaryRef,CFTypeRef)=dlsym(lib,"IOReportCreateSamples");
 CFDictionaryRef (*delta)(CFDictionaryRef,CFDictionaryRef,CFTypeRef)=dlsym(lib,"IOReportCreateSamplesDelta");
 int64_t (*value)(CFDictionaryRef,int)=dlsym(lib,"IOReportSimpleGetIntegerValue");
 NSDictionary *channels=CFBridgingRelease(all(0,0)); NSMutableArray *selected=[NSMutableArray array];
 for(NSDictionary *item in channels[@"IOReportChannels"]) { NSString *s=(__bridge NSString*)group((__bridge CFDictionaryRef)item);if([s isEqualToString:@"Energy Model"]) [selected addObject:item]; }
 NSMutableDictionary *request=[channels mutableCopy];request[@"IOReportChannels"]=selected;CFMutableDictionaryRef subscribed=NULL;
 void *sub=subscribe(NULL,(__bridge CFMutableDictionaryRef)request,&subscribed,0,NULL);
 if(!sub || !subscribed) {fprintf(stderr,"Energy subscription unavailable\n");return 1;}
 int count=atoi(argv[2]);
 CFDictionaryRef before=sample(sub,subscribed,NULL);
 NSDictionary *first=gpu(); NSData *data=[NSJSONSerialization dataWithJSONObject:@{@"initial":first} options:0 error:nil];puts([[NSString alloc]initWithData:data encoding:NSUTF8StringEncoding].UTF8String);fflush(stdout);
 for(int i=0;i<count;i++) {
  double t=NSProcessInfo.processInfo.systemUptime;usleep(5000000);CFDictionaryRef after=sample(sub,subscribed,NULL);double elapsed=NSProcessInfo.processInfo.systemUptime-t;
  CFDictionaryRef difference=delta(before,after,NULL);NSMutableArray *energy=[NSMutableArray array];
  for(NSDictionary *item in ((__bridge NSDictionary*)difference)[@"IOReportChannels"]) {
   CFDictionaryRef cf=(__bridge CFDictionaryRef)item; NSString*n=(__bridge NSString*)name(cf);NSString*u=(__bridge NSString*)unit(cf);
   [energy addObject:@{@"name":n?:@"",@"unit":u?:@"",@"delta":@(value(cf,0))}];
  }
  NSDictionary *row=@{@"seconds":@(elapsed),@"energy":energy,@"gpu":gpu()};data=[NSJSONSerialization dataWithJSONObject:row options:0 error:nil];puts([[NSString alloc]initWithData:data encoding:NSUTF8StringEncoding].UTF8String);fflush(stdout);
  CFRelease(before);CFRelease(difference);before=after;
 }
 CFRelease(before);CFRelease(subscribed);
 }}
