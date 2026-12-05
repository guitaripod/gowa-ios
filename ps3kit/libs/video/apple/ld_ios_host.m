/* The iOS and iPadOS app around the boot harness: everything a desktop gets
 * from its shell and its window system. The game lives in the app's Documents
 * folder (Finder or the Files app copies it there), the log goes to
 * Library/Logs, Documents/gowa.env sets the switches a desktop sets in its
 * environment, and a fullscreen view's CAMetalLayer is what the live draw
 * engine's swap chain presents to. SDL is only the pad and audio backend
 * here; UIKit runs the app, scene-based as the iOS 27 SDK requires. */
#if defined(PS3_IOS)

#import <UIKit/UIKit.h>
#import <QuartzCore/CAMetalLayer.h>
#define SDL_MAIN_HANDLED 1
#include <SDL.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ld_apple_device.h"
#include "ld_ios_host.h"

static char s_documents[1024];
static char s_elf[1024];
static char* s_argv[3];

/** Library/Logs/gowa.log for this launch, the previous launch's kept beside it as gowa.prev.log. stdout shares
 *  stderr's open file, so neither overwrites the other's lines. */
static void ios_open_log(void)
{
    NSString* dir = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Logs"];
    [[NSFileManager defaultManager] createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];
    const char* cur = [[dir stringByAppendingPathComponent:@"gowa.log"] fileSystemRepresentation];
    const char* prev = [[dir stringByAppendingPathComponent:@"gowa.prev.log"] fileSystemRepresentation];
    rename(cur, prev);
    if (!freopen(cur, "w", stderr)) return;
    setvbuf(stderr, NULL, _IOLBF, 0);
    dup2(fileno(stderr), fileno(stdout));
    setvbuf(stdout, NULL, _IOLBF, 0);
}

/** What an iPad needs whatever the desktop defaults say: the native resolution, not the desktop's 2x. */
static void ios_default_env(void)
{
    setenv("PS3_RENDER_SCALE", "100", 1);
}

/** Documents/gowa.env: KEY=VALUE lines, '#' starts a comment line. Each one wins over every default. */
static void ios_load_env(void)
{
    char path[1100], line[512];
    snprintf(path, sizeof path, "%s/gowa.env", s_documents);
    FILE* f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char* p = line;
        while (*p == ' ' || *p == '\t') p++;
        char* eq = strchr(p, '=');
        if (*p == '#' || !eq) continue;
        *eq = 0;
        char* v = eq + 1;
        v[strcspn(v, "\r\n")] = 0;
        for (char* k = eq; k > p && (k[-1] == ' ' || k[-1] == '\t'); ) *--k = 0;
        setenv(p, v, 1);
        fprintf(stderr, "[ios] gowa.env: %s=%s\n", p, v);
    }
    fclose(f);
}

/** The disc's EBOOT.ELF under Documents (GOWA_ELF overrides it); 0 when it is not there. */
static int ios_find_game(void)
{
    const char* over = getenv("GOWA_ELF");
    if (over && *over) snprintf(s_elf, sizeof s_elf, "%s", over);
    else snprintf(s_elf, sizeof s_elf, "%s/disc/PS3_GAME/USRDIR/EBOOT.ELF", s_documents);
    struct stat st;
    if (stat(s_elf, &st) == 0 && st.st_size > 0) return 1;
    fprintf(stderr, "[ios] no game at %s (errno %d)\n", s_elf, errno);
    return 0;
}

static void* ios_harness_thread(void* arg)
{
    (void)arg;
    s_argv[0] = "AscensionRecomp";
    s_argv[1] = s_elf;
    s_argv[2] = NULL;
    fprintf(stderr, "[ios] booting %s\n", s_elf);
    const int rc = ps3_harness_main(2, s_argv);
    fprintf(stderr, "[ios] the harness returned %d\n", rc);
    exit(rc);
    return NULL;
}

/** The boot harness on a thread with a main thread's stack; the UIKit main thread stays free for the run loop. */
static void ios_start_harness(void)
{
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 64u * 1024 * 1024);
    pthread_t t;
    pthread_create(&t, &a, ios_harness_thread, NULL);
    pthread_attr_destroy(&a);
}

@interface GowaMetalView : UIView
@end

@implementation GowaMetalView

+ (Class)layerClass
{
    return [CAMetalLayer class];
}

/** Keeps the layer's drawable at the view's size in pixels, and tells the swap chain. */
- (void)layoutSubviews
{
    [super layoutSubviews];
    CAMetalLayer* layer = (CAMetalLayer*)self.layer;
    const CGFloat scale = self.window.windowScene.screen.nativeScale ?: self.traitCollection.displayScale;
    layer.contentsScale = scale;
    const CGSize px = CGSizeMake(self.bounds.size.width * scale, self.bounds.size.height * scale);
    if (px.width < 1 || px.height < 1) return;
    layer.drawableSize = px;
    rsx_live_draw_apple_set_layer((__bridge void*)layer, (unsigned)px.width, (unsigned)px.height);
}

@end

@interface GowaViewController : UIViewController
@end

@implementation GowaViewController

- (void)loadView
{
    GowaMetalView* v = [[GowaMetalView alloc] initWithFrame:CGRectZero];
    v.backgroundColor = UIColor.blackColor;
    v.multipleTouchEnabled = YES;
    self.view = v;
}

- (BOOL)prefersStatusBarHidden { return YES; }
- (BOOL)prefersHomeIndicatorAutoHidden { return YES; }
- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures { return UIRectEdgeAll; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations { return UIInterfaceOrientationMaskLandscape; }

@end

@interface GowaSceneDelegate : UIResponder <UIWindowSceneDelegate>
@property (strong, nonatomic) UIWindow* window;
@end

@implementation GowaSceneDelegate

- (void)scene:(UIScene*)scene willConnectToSession:(UISceneSession*)session options:(UISceneConnectionOptions*)options
{
    (void)session; (void)options;
    if (![scene isKindOfClass:[UIWindowScene class]]) return;
    UIWindowScene* ws = (UIWindowScene*)scene;
    self.window = [[UIWindow alloc] initWithWindowScene:ws];
    GowaViewController* vc = [[GowaViewController alloc] init];
    self.window.rootViewController = vc;
    [self.window makeKeyAndVisible];
    [vc.view setNeedsLayout];
    [vc.view layoutIfNeeded];
    UIApplication.sharedApplication.idleTimerDisabled = YES;
    static int started;
    if (started) return;
    if (!ios_find_game()) {
        [self showMissingGame:vc];
        return;
    }
    started = 1;
    ios_start_harness();
}

- (void)showMissingGame:(UIViewController*)vc
{
    UIAlertController* a = [UIAlertController
        alertControllerWithTitle:@"Game data missing"
                         message:@"Copy the disc folder (PS3_GAME with the decrypted USRDIR/EBOOT.ELF) into this app's "
                                 @"Documents as \"disc\" with Finder on a Mac or the Files app, then open the app again."
                  preferredStyle:UIAlertControllerStyleAlert];
    dispatch_async(dispatch_get_main_queue(), ^{ [vc presentViewController:a animated:YES completion:nil]; });
}

@end

@interface GowaAppDelegate : UIResponder <UIApplicationDelegate>
@end

@implementation GowaAppDelegate

- (BOOL)application:(UIApplication*)app didFinishLaunchingWithOptions:(NSDictionary*)options
{
    (void)app; (void)options;
    return YES;
}

- (UISceneConfiguration*)application:(UIApplication*)app
    configurationForConnectingSceneSession:(UISceneSession*)session
                                   options:(UISceneConnectionOptions*)options
{
    (void)app; (void)options;
    UISceneConfiguration* c = [[UISceneConfiguration alloc] initWithName:@"Default" sessionRole:session.role];
    c.delegateClass = [GowaSceneDelegate class];
    return c;
}

@end

/** SDL lists the iPad's accelerometer as joystick 0 unless told not to, and cellPad gives host joystick n port n:
 *  the first real controller then lands on port 1, which the game never reads. */
static void ios_pads_only(void)
{
    SDL_SetHint(SDL_HINT_ACCELEROMETER_AS_JOYSTICK, "0");
}

int main(int argc, char** argv)
{
    @autoreleasepool {
        ios_open_log();
        snprintf(s_documents, sizeof s_documents, "%s",
                 [[NSHomeDirectory() stringByAppendingPathComponent:@"Documents"] fileSystemRepresentation]);
        mkdir(s_documents, 0755);
        ios_default_env();
        ios_load_env();
        if (chdir(s_documents) != 0) fprintf(stderr, "[ios] chdir %s: errno %d\n", s_documents, errno);
        SDL_SetMainReady();
        SDL_SetHint(SDL_HINT_AUDIO_CATEGORY, "playback");
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
        ios_pads_only();
        return UIApplicationMain(argc, argv, nil, NSStringFromClass([GowaAppDelegate class]));
    }
}

#endif
