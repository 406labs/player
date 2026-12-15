#import <QuickLookThumbnailing/QuickLookThumbnailing.h>
#import "Thumbnail.h"

@interface PlayerThumbnailProvider : QLThumbnailProvider
@end

@implementation PlayerThumbnailProvider
- (void)provideThumbnailForFileRequest:(QLFileThumbnailRequest *)request
                     completionHandler:(void (^)(QLThumbnailReply *, NSError *))handler {
    CGSize size = request.maximumSize;
    int side = MIN(1024, ceil(MAX(size.width, size.height) * request.scale));
    CGImageRef image = copyThumbnail(request.fileURL, side);
    if (!image) {
        handler(nil, [NSError errorWithDomain:QLThumbnailErrorDomain code:QLThumbnailErrorGenerationFailed userInfo:nil]);
        return;
    }
    CGFloat width = CGImageGetWidth(image), height = CGImageGetHeight(image);
    CGFloat fit = MIN(size.width / width, size.height / height);
    CGSize canvas = CGSizeMake(MAX(request.minimumSize.width, width * fit),
                               MAX(request.minimumSize.height, height * fit));
    CGRect rect = CGRectMake((canvas.width - width * fit) / 2, (canvas.height - height * fit) / 2,
                             width * fit, height * fit);
    // Quick Look can cache and reuse this image after a default-app change.
    id retainedImage = CFBridgingRelease(image);
    handler([QLThumbnailReply replyWithContextSize:canvas drawingBlock:^BOOL(CGContextRef context) {
        CGContextDrawImage(context, rect, (__bridge CGImageRef)retainedImage);
        return YES;
    }], nil);
}
@end
