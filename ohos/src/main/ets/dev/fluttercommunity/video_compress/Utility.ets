/*
 * Copyright (c) 2024 Shenzhen Kaihong Digital Industry Development Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

import { Log } from '@ohos/flutter_ohos';
import fs from '@ohos.file.fs';
import media from '@ohos.multimedia.media';
import { common } from '@kit.AbilityKit';
import { TAG } from './Const';
import FFmpegNapi from 'libvideocompress.so';

interface AVPlayerMediaInfo {
  track_index: number;
  track_type: number;
  codec_mime: string;
  duration: number;
  bitrate: number;
  width: number;
  height: number;
  frame_rate: number;
  channel_count: number;
  sample_rate: number;
}

export class Unity {
  context: common.UIAbilityContext;

  constructor(context: common.UIAbilityContext) {
    this.context = context;
  }

  /**
   * https://developer.huawei.com/consumer/cn/doc/harmonyos-guides-V5/avmetadataextractor-0000001813575908-V5
   * @param path
   * @returns
   */
  async getMediaInfoJson(path: string): Promise<Record<string, string | boolean | number>> {
    Log.i(TAG, `getMediaInfoJson ` + path)
    let file = fs.openSync(path, 0o0);
    let fileSize: number = fs.statSync(path).size;
    let avMetadataExtractor: media.AVMetadataExtractor = await media.createAVMetadataExtractor()
    avMetadataExtractor.fdSrc = file
    let metadata = await avMetadataExtractor.fetchMetadata()
    Log.d(TAG, `get meta data, ${JSON.stringify(metadata)}`)
    await avMetadataExtractor.release()
    const title = metadata.title
    const author = metadata.author
    let duration = metadata.duration ? Number(metadata.duration) : 0;
    let width = metadata.videoWidth ? Number(metadata.videoWidth) : 0;
    let height = metadata.videoHeight ? Number(metadata.videoHeight) : 0;
    const videoOrientation = metadata.videoOrientation ? Number(metadata.videoOrientation) : 0;
    // 根据视频旋转方向调整宽高：90° 或 270° 时宽高互换
    if (videoOrientation === 90 || videoOrientation === 270) {
      const tmp = width;
      width = height;
      height = tmp;
    }
    // 4. 遍历轨道信息
    let frameRate = 0;
    let bitrate = 0;
    let hevc = false;
    if (metadata.tracks) {
      for (const track of metadata.tracks) {
        // 筛选视频轨道
        if (track[media.MediaDescriptionKey.MD_KEY_TRACK_TYPE] === media.MediaType.MEDIA_TYPE_VID) {
          const trackIdx = track[media.MediaDescriptionKey.MD_KEY_TRACK_INDEX];
          frameRate = track[media.MediaDescriptionKey.MD_KEY_FRAME_RATE] as number;
          bitrate = track[media.MediaDescriptionKey.MD_KEY_BITRATE] as number;
          console.info(`Video Track ${trackIdx}: ${width}x${height}`);
          hevc = track[media.MediaDescriptionKey.MD_KEY_CODEC_MIME] == 'video/hevc';
        }
      }
    }
    // 通过 FFmpegKit 获取原始日志信息
    let videoText = '';
    try {
      const logs = FFmpegNapi.getFFmpegLog(path) as string;
      const lines = logs.split('\n');
      for (const line of lines) {
        // 解析时长，格式如 "Duration: 00:01:23.45"
        if (line.includes('Duration:')) {
          const durMatch = line.match(/(\d{2}):(\d{2}):(\d{2})\.(\d{2})/);
          if (durMatch) {
            const hours = parseInt(durMatch[1]);
            const minutes = parseInt(durMatch[2]);
            const seconds = parseInt(durMatch[3]);
            const ms = parseInt(durMatch[4]);
            duration = (hours * 3600 + minutes * 60 + seconds) * 1000 + ms * 10;
          }
        }
        // 解析视频流信息
        if (line.includes(': Video:')) {
          videoText = line.trim();
          if (!hevc) {
            hevc = line.includes('hevc');
          }
        }
      }
      // 从 videoText 解析 bitrate，格式如 "3822 kb/s"
      if (videoText.length > 0) {
        const bitrateMatch = videoText.match(/(\d+)\s*kb\/s/);
        if (bitrateMatch) {
          bitrate = parseInt(bitrateMatch[1]);
        }
      }
      Log.d(TAG, `ffmpeg videoText: ${videoText}`);
    } catch (e) {
      Log.e(TAG, `ffmpeg getFFmpegLog error: ${e}`);
    }

    const result = {
      'path': path,
      'title': title,
      'author': author,
      'width': width,
      'height': height,
      'duration': duration,
      'filesize': fileSize,
      'orientation': videoOrientation,
      'framerate':frameRate,
      'bitrate':bitrate,
      'hevc':hevc,
      'videoText': videoText

    } as Record<string, string | boolean | number>

    Log.d(TAG, `get meta data result, ${JSON.stringify(result)}`)

    return result
  }

  /**
   * 由于AVMetadataExtractor获取到的信息不全，用AVPlayer获取
   * @param _path
   * @returns
   */
  getMediaInfoJsonByAVPlayer(_path: string): Promise<AVPlayerMediaInfo> {
    return new Promise(async resolve => {
      // 创建avPlayer实例对象
      let avPlayer: media.AVPlayer = await media.createAVPlayer();
      avPlayer.on('stateChange', async (state: string, reason: media.StateChangeReason) => {
        if (state === 'initialized') {
          avPlayer.prepare();
        } else if (state === 'prepared') {
          const trackList = await avPlayer.getTrackDescription()
          Log.d(TAG, JSON.stringify(trackList))
          const videoTrack = trackList.find((track) => track['track_type'] === 1)!
          const r = {
            'track_index': videoTrack['track_index'] as number,
            'track_type': videoTrack['track_type'] as number,
            'codec_mime': videoTrack['codec_mime'] as string,
            'duration': avPlayer.duration,
            'bitrate': videoTrack['bitrate'] as number,
            'width': videoTrack['width'] as number,
            'height': videoTrack['height'] as number,
            'frame_rate': videoTrack['frame_rate'] as number,
            'channel_count': videoTrack['channel_count'] as number,
            'sample_rate': videoTrack['sample_rate'] as number,
          } as AVPlayerMediaInfo;
          avPlayer.stop(); //调用播放结束接口
          avPlayer.release();
          resolve(r);
        } else if (state === 'playing') {
          avPlayer.stop(); //调用播放结束接口
          avPlayer.release();
        }
      })
      let fdPath = 'fd://';
      // 通过UIAbilityContext获取沙箱地址filesDir，以Stage模型为例
      // let pathDir = this.context.filesDir;
      // let path = pathDir + _path;
      // 打开相应的资源文件地址获取fd，并为url赋值触发initialized状态机上报
      Log.d(TAG, `get meta data 2 path, ${_path}`)
      let file = await fs.open(_path);
      fdPath = fdPath + '' + file.fd;
      Log.d(TAG, `get meta data 2 fdPath, ${fdPath}`)
      avPlayer.url = fdPath;
    });
  }
}