/*
 * Copyright © 2026 Owlet Records
 *
 * This file is part of Feathers.
 *
 * Feathers is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software Foundation,
 * either version 3 of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
 * without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program.
 * If not, see <https://www.gnu.org/licenses/>.
 *
 * --- Additional terms under GNU GPL version 3 section 7 ---
 * This file requires preservation of the above copyright notice and author attribution
 * in all copies or substantial portions of this file.
 */
#if defined(__APPLE__)

#include "plugin/update_fetch.h"

#import <Foundation/Foundation.h>

// NSURLSession, ephemeral (no cookies, no cache, no credential storage), the system trust store with App Transport Security's defaults (HTTPS, valid certificate),
// a delegate that follows no redirect and stops a body past update::kMaxBody. A fixed User-Agent. 5 s in all. Cancel cancels the task and waits at most one second for the task's own completion callback.

@interface FeathersUpdateDelegate : NSObject <NSURLSessionDataDelegate>
@property(nonatomic, strong) NSMutableData* body;
@property(nonatomic, assign) BOOL tooBig;
@property(nonatomic, assign) BOOL finished;
@property(nonatomic, assign) BOOL failed;
@property(nonatomic, assign) NSInteger status;
@property(nonatomic, strong) dispatch_semaphore_t done;
@end

@implementation FeathersUpdateDelegate
- (void)URLSession:(NSURLSession*)session
                          task:(NSURLSessionTask*)task
    willPerformHTTPRedirection:(NSHTTPURLResponse*)response
                    newRequest:(NSURLRequest*)request
             completionHandler:(void (^)(NSURLRequest*))completionHandler {
	completionHandler(nil); // follow nothing: the answer is the redirect's, which is not a version file
}
- (void)URLSession:(NSURLSession*)session
              dataTask:(NSURLSessionDataTask*)task
    didReceiveResponse:(NSURLResponse*)response
     completionHandler:(void (^)(NSURLSessionResponseDisposition))completionHandler {
	self.status = [response isKindOfClass:[NSHTTPURLResponse class]] ? ((NSHTTPURLResponse*)response).statusCode : 0;
	completionHandler(NSURLSessionResponseAllow);
}
- (void)URLSession:(NSURLSession*)session dataTask:(NSURLSessionDataTask*)task didReceiveData:(NSData*)data {
	if (self.body.length + data.length > feathers::update::kMaxBody) {
		self.tooBig = YES;
		[task cancel];
		return;
	}
	[self.body appendData:data];
}
- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task didCompleteWithError:(NSError*)error {
	self.failed = error != nil;
	self.finished = YES;
	dispatch_semaphore_signal(self.done);
}
@end

namespace feathers::update {

bool systemFetchAvailable() {
	return true;
}

Fetcher makeSystemFetcher() {
	return [](Cancel& cancel) -> FetchResult {
		@autoreleasepool {
			FeathersUpdateDelegate* delegate = [[FeathersUpdateDelegate alloc] init];
			delegate.body = [NSMutableData data];
			delegate.done = dispatch_semaphore_create(0);
			NSURLSessionConfiguration* config = [NSURLSessionConfiguration ephemeralSessionConfiguration];
			config.HTTPCookieAcceptPolicy = NSHTTPCookieAcceptPolicyNever;
			config.HTTPShouldSetCookies = NO;
			config.requestCachePolicy = NSURLRequestReloadIgnoringLocalCacheData;
			config.URLCache = nil;
			config.timeoutIntervalForRequest = 5.0;
			config.timeoutIntervalForResource = 5.0;
			config.HTTPAdditionalHeaders = @{ @"User-Agent" : @"feathers-update-check" };
			NSURLSession* session = [NSURLSession sessionWithConfiguration:config delegate:delegate delegateQueue:nil];
			NSURL* url = [NSURL URLWithString:[NSString stringWithUTF8String:kVersionUrl]];
			NSURLSessionDataTask* task = [session dataTaskWithURL:url];
			cancel.onCancel([task] { [task cancel]; });
			[task resume];
			// Slices of 50 ms, so a cancel that did not reach the task (it was not yet set) is still seen.
			while (dispatch_semaphore_wait(delegate.done, dispatch_time(DISPATCH_TIME_NOW, 50 * NSEC_PER_MSEC)) != 0) {
				if (cancel.requested()) {
					[task cancel];
					// A cancelled task still reports (didCompleteWithError) on the session's queue: wait for it, bounded, so the delegate is quiet before the session is torn down and the
					// caller (the checker's destructor, which joins this thread) never waits on the network, only on this one second at most.
					dispatch_semaphore_wait(delegate.done, dispatch_time(DISPATCH_TIME_NOW, 1000 * NSEC_PER_MSEC));
					break;
				}
			}
			cancel.onCancel(nullptr);
			[session invalidateAndCancel];
			FetchResult result;
			if (!cancel.requested() && delegate.finished && !delegate.failed && !delegate.tooBig && delegate.status == 200) {
				const std::string body(static_cast<const char*>(delegate.body.bytes), delegate.body.length);
				if (const auto version = versionFromFile(body)) {
					result.ok = true;
					result.version = toString(*version);
				}
			}
			return result;
		}
	};
}

} // namespace feathers::update

#endif
