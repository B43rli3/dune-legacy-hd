
#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <misc/MacFunctions.h>

#include <mach/mach.h>
#include <malloc/malloc.h>
#include <string.h>

static char macLanguage[3] = "  ";

const char* getMacLanguage() {
	NSUserDefaults * userDefaults = [NSUserDefaults standardUserDefaults];
	NSArray * languageArray = [userDefaults objectForKey:@"AppleLanguages"];
	NSString * firstLanguage = [languageArray objectAtIndex:0];
	
	macLanguage[0] = [firstLanguage characterAtIndex:0];
	macLanguage[1] = [firstLanguage characterAtIndex:1];
		
	return macLanguage;
}

void getMacApplicationSupportFolder(char* buffer, int len) {
	FSRef appSupportFolder;
	OSErr error = noErr;
	NSString* appSupportFolderString;
	
	error = FSFindFolder(kUserDomain, kApplicationSupportFolderType, true, &appSupportFolder);

	if(error == noErr) {
		CFURLRef url = CFURLCreateFromFSRef(kCFAllocatorDefault, &appSupportFolder);
		appSupportFolderString = [(__bridge NSURL*) url path];
		CFRelease(url);
	} else {
		appSupportFolderString = [@"~/Library/Application Support" stringByExpandingTildeInPath];
	}
	
	[appSupportFolderString getCString:buffer maxLength:len-1 encoding:NSUTF8StringEncoding];
}


void getMacMemory(MacMemory* memory) {
	memset(memory, 0, sizeof(*memory));

	task_vm_info_data_t info;
	memset(&info, 0, sizeof(info));
	mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
	if(task_info(mach_task_self(), TASK_VM_INFO, (task_info_t) &info, &count) == KERN_SUCCESS) {
		memory->footprint = (double) info.phys_footprint;
		memory->peakFootprint = (double) info.ledger_phys_footprint_peak;
		memory->graphics = (double) info.ledger_tag_graphics_footprint;
	}

	malloc_statistics_t statistics;
	memset(&statistics, 0, sizeof(statistics));
	malloc_zone_statistics(NULL, &statistics);
	memory->mallocUsed = (double) statistics.size_in_use;
	memory->mallocHeld = (double) statistics.size_allocated;

	// the same device object that SDL uses, so it counts the textures of the game
	id<MTLDevice> device = MTLCreateSystemDefaultDevice();
	memory->metal = (device != nil) ? (double) device.currentAllocatedSize : 0.0;
}
