// FM Engine game player for iOS / iPadOS.
//
// A full-screen WKWebView runs the exported game bundle (<App>.app/data: index.html, js/,
// wasm/fm_engine.js = the C++ engine compiled to WebAssembly, game/project.fm). The files are
// served by a WKURLSchemeHandler on fmgame://game/ so fetch() works without any network access.
// The page reports "ready" / errors through webkit.messageHandlers.fmPlayer; the app prints them
// (stdout + NSLog) as "FM_PLAYER_READY {...}" / "FM_PLAYER_ERROR {...}".
//
// Launch argument `--fmprobe <node>` (used by the export smoke test) is passed to the page.
#import <UIKit/UIKit.h>
#import <WebKit/WebKit.h>

#include <cstdio>

static NSString* const kScheme = @"fmgame";

@interface FMSchemeHandler : NSObject <WKURLSchemeHandler>
@end

@implementation FMSchemeHandler
- (NSString*)mimeFor:(NSString*)ext {
    static NSDictionary<NSString*, NSString*>* m;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
      m = @{@"html" : @"text/html; charset=utf-8", @"js" : @"text/javascript; charset=utf-8", @"mjs" : @"text/javascript; charset=utf-8",
            @"json" : @"application/json; charset=utf-8", @"wasm" : @"application/wasm", @"css" : @"text/css; charset=utf-8",
            @"png" : @"image/png", @"jpg" : @"image/jpeg", @"jpeg" : @"image/jpeg", @"webp" : @"image/webp", @"svg" : @"image/svg+xml",
            @"ogg" : @"audio/ogg", @"mp3" : @"audio/mpeg", @"wav" : @"audio/wav", @"woff2" : @"font/woff2", @"ttf" : @"font/ttf",
            @"txt" : @"text/plain; charset=utf-8"};
    });
    NSString* t = m[ext.lowercaseString];
    return t ? t : @"application/octet-stream";
}

- (void)webView:(WKWebView*)webView startURLSchemeTask:(id<WKURLSchemeTask>)task {
    NSURL* url = task.request.URL;
    NSString* path = url.path.length ? url.path : @"/index.html";
    if ([path hasSuffix:@"/"]) path = [path stringByAppendingString:@"index.html"];
    NSString* root = [[NSBundle mainBundle].bundlePath stringByAppendingPathComponent:@"data"];
    NSData* data = nil;
    NSError* readError = nil;
    NSString* file = [root stringByAppendingPathComponent:path];
    if ([path rangeOfString:@".."].location == NSNotFound) data = [NSData dataWithContentsOfFile:file options:0 error:&readError];
    NSInteger status = data ? 200 : 404;
    if (!data) {
        NSArray* inRoot = [NSFileManager.defaultManager contentsOfDirectoryAtPath:root error:nil];
        NSArray* inBundle = [NSFileManager.defaultManager contentsOfDirectoryAtPath:[NSBundle mainBundle].bundlePath error:nil];
        NSLog(@"FM_PLAYER_LOG 404 %@ -> %@ (%@) | data/: %@ | bundle: %@", path, file, readError.localizedDescription,
              [inRoot componentsJoinedByString:@","], [inBundle componentsJoinedByString:@","]);
        data = [@"not found" dataUsingEncoding:NSUTF8StringEncoding];
    }
    NSDictionary* headers = @{
        @"Content-Type" : status == 200 ? [self mimeFor:path.pathExtension] : @"text/plain",
        @"Content-Length" : [NSString stringWithFormat:@"%lu", (unsigned long)data.length],
        @"Cache-Control" : @"no-cache",
    };
    NSHTTPURLResponse* res = [[NSHTTPURLResponse alloc] initWithURL:url statusCode:status HTTPVersion:@"HTTP/1.1" headerFields:headers];
    [task didReceiveResponse:res];
    [task didReceiveData:data];
    [task didFinish];
}

- (void)webView:(WKWebView*)webView stopURLSchemeTask:(id<WKURLSchemeTask>)task {
}
@end

@interface FMGameViewController : UIViewController <WKScriptMessageHandler, WKNavigationDelegate>
@property(nonatomic, strong) WKWebView* web;
@property(nonatomic, strong) FMSchemeHandler* handler;
@property(nonatomic) BOOL reported;
@end

// Page console + uncaught errors -> the app log ("FM_PLAYER_LOG ..."), so a game that fails before
// it can report is still diagnosable from Xcode's console / `log stream` / CI.
static NSString* const kConsoleBridge =
    @"(function(){var h=window.webkit&&webkit.messageHandlers&&webkit.messageHandlers.fmLog;if(!h)return;"
     "function s(a){try{return Array.prototype.map.call(a,function(x){return (x&&x.stack)?String(x.stack):(typeof x==='object'?JSON.stringify(x):String(x));}).join(' ');}catch(e){return String(a[0]);}}"
     "['log','info','warn','error'].forEach(function(k){var o=console[k];console[k]=function(){try{h.postMessage(k+': '+s(arguments).slice(0,2000));}catch(e){}"
     "return o&&o.apply(console,arguments);};});"
     "window.addEventListener('error',function(e){h.postMessage('uncaught: '+(e.message||'')+' @ '+(e.filename||'')+':'+(e.lineno||0));});"
     "window.addEventListener('unhandledrejection',function(e){var r=e.reason;h.postMessage('unhandled rejection: '+(r&&r.stack?r.stack:String(r)));});})();";

@implementation FMGameViewController
- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = UIColor.blackColor;
    self.handler = [FMSchemeHandler new];
    WKWebViewConfiguration* cfg = [WKWebViewConfiguration new];
    [cfg setURLSchemeHandler:self.handler forURLScheme:kScheme];
    [cfg.userContentController addScriptMessageHandler:self name:@"fmPlayer"];
    [cfg.userContentController addScriptMessageHandler:self name:@"fmLog"];
    [cfg.userContentController addUserScript:[[WKUserScript alloc] initWithSource:kConsoleBridge
                                                                     injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                                                  forMainFrameOnly:YES]];
    cfg.allowsInlineMediaPlayback = YES;
    cfg.mediaTypesRequiringUserActionForPlayback = WKAudiovisualMediaTypeNone;
    self.web = [[WKWebView alloc] initWithFrame:self.view.bounds configuration:cfg];
    self.web.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    self.web.opaque = YES;
    self.web.backgroundColor = UIColor.blackColor;
    self.web.scrollView.scrollEnabled = NO;
    self.web.scrollView.bounces = NO;
    self.web.scrollView.contentInsetAdjustmentBehavior = UIScrollViewContentInsetAdjustmentNever;
    self.web.navigationDelegate = self;
    if (@available(iOS 16.4, *)) self.web.inspectable = YES;
    [self.view addSubview:self.web];

    NSString* address = [NSString stringWithFormat:@"%@://game/index.html", kScheme];
    NSArray<NSString*>* args = NSProcessInfo.processInfo.arguments;
    NSUInteger i = [args indexOfObject:@"--fmprobe"];
    if (i != NSNotFound && i + 1 < args.count) {
        NSString* probe = [args[i + 1] stringByAddingPercentEncodingWithAllowedCharacters:NSCharacterSet.URLQueryAllowedCharacterSet];
        address = [address stringByAppendingFormat:@"?fmprobe=%@", probe];
    }
    NSLog(@"FM_PLAYER_LOG loading %@", address);
    [self.web loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:address]]];
    if ([args containsObject:@"--fmprobe"]) {
        // Smoke-test watchdog: describe what the page shows when no report arrived.
        __weak FMGameViewController* weak = self;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(90 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
          FMGameViewController* me = weak;
          if (!me || me.reported) return;
          [me.web evaluateJavaScript:@"location.href+' | status: '+((document.getElementById('fm-status')||{}).textContent||'')+' | error: '+"
                                      "((document.querySelector('#fm-error pre')||{}).textContent||'')+' | webgl2: '+!!document.createElement('canvas').getContext('webgl2')"
                   completionHandler:^(id value, NSError* error) {
                     NSLog(@"FM_PLAYER_LOG watchdog (no report after 90 s): %@ %@", value ? value : @"", error ? error.localizedDescription : @"");
                   }];
        });
    }
}

- (void)report:(NSString*)line {
    printf("%s\n", line.UTF8String);
    fflush(stdout);
    NSLog(@"%@", line);
}

- (void)userContentController:(WKUserContentController*)ucc didReceiveScriptMessage:(WKScriptMessage*)message {
    NSString* json = [message.body isKindOfClass:NSString.class] ? message.body : [message.body description];
    if ([message.name isEqualToString:@"fmLog"]) {
        NSLog(@"FM_PLAYER_LOG console %@", json);
        return;
    }
    self.reported = YES;
    BOOL ready = [json rangeOfString:@"\"event\":\"ready\""].location != NSNotFound;
    [self report:[NSString stringWithFormat:@"%@ %@", ready ? @"FM_PLAYER_READY" : @"FM_PLAYER_ERROR", json]];
}

- (void)webView:(WKWebView*)webView didFinishNavigation:(WKNavigation*)nav {
    NSLog(@"FM_PLAYER_LOG page loaded %@", webView.URL.absoluteString);
}

- (void)webView:(WKWebView*)webView didFailNavigation:(WKNavigation*)nav withError:(NSError*)error {
    [self report:[NSString stringWithFormat:@"FM_PLAYER_ERROR {\"event\":\"error\",\"message\":\"page failed: %@\"}", error.localizedDescription]];
}

- (void)webView:(WKWebView*)webView didFailProvisionalNavigation:(WKNavigation*)nav withError:(NSError*)error {
    [self report:[NSString stringWithFormat:@"FM_PLAYER_ERROR {\"event\":\"error\",\"message\":\"page load failed: %@\"}", error.localizedDescription]];
}

- (void)webViewWebContentProcessDidTerminate:(WKWebView*)webView {
    [self report:@"FM_PLAYER_ERROR {\"event\":\"error\",\"message\":\"the web content process terminated; reloading\"}"];
    [webView reload];
}

- (BOOL)prefersStatusBarHidden { return YES; }
- (BOOL)prefersHomeIndicatorAutoHidden { return YES; }
- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures { return UIRectEdgeAll; }
@end

@interface FMAppDelegate : UIResponder <UIApplicationDelegate>
@property(nonatomic, strong) UIWindow* window;
@end

@implementation FMAppDelegate
- (BOOL)application:(UIApplication*)app didFinishLaunchingWithOptions:(NSDictionary*)options {
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.rootViewController = [FMGameViewController new];
    [self.window makeKeyAndVisible];
    return YES;
}
@end

int main(int argc, char* argv[]) {
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, NSStringFromClass(FMAppDelegate.class));
    }
}
