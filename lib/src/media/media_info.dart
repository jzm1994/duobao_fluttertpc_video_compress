import 'dart:ffi';
import 'dart:io';

class MediaInfo {
  String? path;
  String? title;
  String? author;
  int? width;
  int? height;
  int? bitrate;
  int? frameRate;
  String? videoText;
  bool? hevc;

  /// [Android] API level 17
  int? orientation;

  /// bytes
  int? filesize; // filesize
  /// milliseconds
  int? duration;
  bool? isCancel;
  int? code;
  File? file;

  MediaInfo({
    required this.path,
    this.title,
    this.author,
    this.width,
    this.height,
    this.orientation,
    this.filesize,
    this.duration,
    this.isCancel,
    this.file,
  });

  MediaInfo.fromJson(Map<String, dynamic> json) {
    path = json['path'];
    title = json['title'];
    author = json['author'];
    width = json['width'];
    height = json['height'];
    bitrate = json['bitrate'];
    frameRate = json['framerate'];
    hevc = json['hevc'];
    videoText = json['videoText'];
    orientation = json['orientation'];
    filesize = json['filesize'];
    duration = int.tryParse('${json['duration']}');
    isCancel = json['isCancel'];
    code = json['code'];
    file = path != null ? File(path!) : null;
  }

  Map<String, dynamic> toJson() {
    final data = <String, dynamic>{};
    data['path'] = path;
    data['title'] = title;
    data['author'] = author;
    data['width'] = width;
    data['height'] = height;
   if (hevc != null) {
      data['hevc'] = hevc;
    }
    if (bitrate != null) {
      data['bitrate'] = bitrate;
    }
    if (frameRate != null) {
      data['frameRate'] = frameRate;
    }
    if (orientation != null) {
      data['orientation'] = orientation;
    }
    if (videoText != null) {
      data['videoText'] = videoText;
    }
    data['filesize'] = filesize;
    data['duration'] = duration;
    if (isCancel != null) {
      data['isCancel'] = isCancel;
    }
    if (code != null) {
      data['code'] = code;
    }
    data['file'] = path != null ? File(path!).toString() : null;
    return data;
  }
}
