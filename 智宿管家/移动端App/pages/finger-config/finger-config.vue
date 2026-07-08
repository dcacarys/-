<template>
	<view class="page">
		<view class="topbar">
			<button class="back-btn" @click="goBack">返回</button>
			<view class="page-title">指纹配置</view>
		</view>

		<view class="panel">
			<view class="data-section">
				<view class="section-title">指纹数据</view>
				<view class="data-display">{{ displayData || '暂无数据' }}</view>
				<view class="tips">最后更新：{{ updateTime }}</view>
			</view>

			<view class="config-buttons">
				<button class="control-btn read-btn" @click="sendEnrollCommand">配置指纹</button>
				<button class="control-btn write-btn" @click="sendViewCommand">查看指纹</button>
				<button class="control-btn config-btn" @click="sendCountCommand">指纹数量</button>
			</view>

			<view class="status-section">
				<view class="status-title">操作状态</view>
				<view class="status-message">{{ statusMessage }}</view>
			</view>
		</view>
	</view>
</template>

<script>
const { createCommonToken } = require('@/key.js')

export default {
	data() {
		return {
			displayData: '暂无数据',
			statusMessage: '等待操作...',
			updateTime: '--',
			token: null,
			timer: null
		}
	},
	onLoad() {
		this.initToken()
	},
	onShow() {
		this.startDataRefresh()
	},
	onHide() {
		this.stopDataRefresh()
	},
	onUnload() {
		this.stopDataRefresh()
	},
	methods: {
		initToken() {
			try {
				const params = {
					author_key: 'MWQ4ZmQ2NWJlOGQ0NDA3YTg4YzJmNmQ3ZTA5ZTM1MGM=',
					version: '2022-05-01',
					user_id: '421372'
				}
				this.token = createCommonToken(params)
			} catch (error) {
				console.error('Token 初始化失败:', error)
				this.statusMessage = '认证初始化失败'
			}
		},
		startDataRefresh() {
			this.stopDataRefresh()
			this.timer = setInterval(() => {
				this.fetchFingerData()
			}, 2000)
		},
		stopDataRefresh() {
			if (this.timer) {
				clearInterval(this.timer)
				this.timer = null
			}
		},
		goBack() {
			uni.navigateBack()
		},
		sendEnrollCommand() {
			this.sendFingerCommand('指纹配置')
		},
		sendViewCommand() {
			this.sendFingerCommand('查看指纹')
		},
		sendCountCommand() {
			this.sendFingerCommand('指纹数')
		},
		sendFingerCommand(command) {
			this.statusMessage = `正在发送 ${command} 指令...`
			uni.request({
				url: 'https://iot-api.heclouds.com/thingmodel/set-device-desired-property',
				method: 'POST',
				data: {
					product_id: 'CC3Z1xRJv3',
					device_name: 'test_1',
					params: {
						Data: command
					}
				},
				header: {
					authorization: this.token
				},
				success: (res) => {
					console.log('指纹指令发送成功:', res)
					this.statusMessage = `${command} 指令已发送`
					uni.showToast({
						title: '指令已发送',
						icon: 'success'
					})
					setTimeout(() => {
						this.fetchFingerData()
					}, 1000)
				},
				fail: (err) => {
					console.error('指纹指令发送失败:', err)
					this.statusMessage = `${command} 指令发送失败`
					uni.showToast({
						title: '指令发送失败',
						icon: 'none'
					})
				}
			})
		},
		fetchFingerData() {
			uni.request({
				url: 'https://iot-api.heclouds.com/thingmodel/query-device-property',
				method: 'GET',
				data: {
					product_id: 'CC3Z1xRJv3',
					device_name: 'test_1'
				},
				header: {
					authorization: this.token
				},
				success: (res) => {
					if (res.data && res.data.data) {
						res.data.data.forEach(item => {
							if (item.identifier === 'Data' && item.value) {
								this.displayData = item.value
							}
							if (item.identifier === 'Finger' && item.value !== undefined) {
								this.displayData = `指纹模块数值：${item.value}`
							}
						})
						this.updateTime = this.getCurrentTime()
					}
				},
				fail: (err) => {
					console.error('指纹数据读取失败:', err)
				}
			})
		},
		getCurrentTime() {
			const now = new Date()
			const hours = now.getHours().toString().padStart(2, '0')
			const minutes = now.getMinutes().toString().padStart(2, '0')
			const seconds = now.getSeconds().toString().padStart(2, '0')
			return `${hours}:${minutes}:${seconds}`
		}
	}
}
</script>

<style>
.page {
	min-height: 100vh;
	background: #eef5f8;
	padding: 28rpx;
	box-sizing: border-box;
}

.topbar {
	display: flex;
	align-items: center;
	gap: 24rpx;
	margin-bottom: 26rpx;
}

.back-btn {
	width: 140rpx;
	height: 68rpx;
	line-height: 68rpx;
	border-radius: 12rpx;
	background: #fff;
	color: #17202a;
	font-size: 28rpx;
}

.page-title {
	font-size: 40rpx;
	font-weight: 700;
	color: #17202a;
}

.panel {
	background: #fff;
	border: 2rpx solid #d9e5ea;
	border-radius: 16rpx;
	padding: 28rpx;
}

.data-section,
.status-section {
	padding: 24rpx;
	background: #f6fafb;
	border-radius: 14rpx;
}

.section-title,
.status-title {
	font-size: 28rpx;
	font-weight: 700;
	color: #17202a;
	margin-bottom: 18rpx;
}

.data-display {
	min-height: 88rpx;
	padding: 20rpx;
	background: #fff;
	border-radius: 12rpx;
	font-size: 28rpx;
	color: #17202a;
	word-break: break-all;
}

.tips {
	margin-top: 16rpx;
	font-size: 24rpx;
	color: #84919a;
}

.config-buttons {
	display: flex;
	flex-direction: column;
	gap: 18rpx;
	margin: 28rpx 0;
}

.control-btn {
	height: 86rpx;
	line-height: 86rpx;
	border-radius: 12rpx;
	color: #fff;
	font-size: 30rpx;
}

.read-btn {
	background: #5f3dc4;
}

.write-btn {
	background: #1f7a8c;
}

.config-btn {
	background: #f08c00;
}

.status-message {
	font-size: 26rpx;
	color: #3d4b55;
	word-break: break-all;
}
</style>
